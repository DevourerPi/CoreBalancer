#include "Scanner.h"
#include "Config.h"

#include <TlHelp32.h>
#include <algorithm>
#include <bit>
#include <set>

namespace cb {

namespace {

using PfnGetThreadDescription = HRESULT(WINAPI*)(HANDLE, PWSTR*);

PfnGetThreadDescription ResolveGetThreadDescription() {
    static PfnGetThreadDescription pfn = []() -> PfnGetThreadDescription {
        HMODULE hMod = GetModuleHandleW(L"kernelbase.dll");
        if (!hMod) {
            hMod = GetModuleHandleW(L"kernel32.dll");
        }
        if (!hMod) {
            return nullptr;
        }
        return reinterpret_cast<PfnGetThreadDescription>(GetProcAddress(hMod, "GetThreadDescription"));
    }();
    return pfn;
}

struct FindMainWndCtx {
    DWORD pid = 0;
    DWORD mainTid = 0;
};

BOOL CALLBACK EnumMainWindowProc(HWND hwnd, LPARAM lParam) {
    auto* ctx = reinterpret_cast<FindMainWndCtx*>(lParam);
    DWORD wndPid = 0;
    DWORD wndTid = GetWindowThreadProcessId(hwnd, &wndPid);
    if (wndPid == ctx->pid && IsWindowVisible(hwnd) && GetWindow(hwnd, GW_OWNER) == nullptr) {
        ctx->mainTid = wndTid;
        return FALSE;
    }
    return TRUE;
}

DWORD FindMainWindowTid(DWORD pid) {
    FindMainWndCtx ctx{ pid, 0 };
    EnumWindows(EnumMainWindowProc, reinterpret_cast<LPARAM>(&ctx));
    return ctx.mainTid;
}

uint64_t FileTimeToUInt64(const FILETIME& ft) {
    ULARGE_INTEGER uli;
    uli.LowPart = ft.dwLowDateTime;
    uli.HighPart = ft.dwHighDateTime;
    return uli.QuadPart;
}

} // namespace

ThreadScanner::ThreadScanner() {
    QueryPerformanceFrequency(&m_qpcFreq);
}

ThreadScanner::~ThreadScanner() {
    for (auto& [tid, cached] : m_cache) {
        if (cached.handle != nullptr) {
            CloseHandle(cached.handle);
        }
    }
    m_cache.clear();
}

HANDLE ThreadScanner::GetCachedHandle(DWORD tid) const {
    auto it = m_cache.find(tid);
    return (it != m_cache.end()) ? it->second.handle : nullptr;
}

ScanSnapshot ThreadScanner::Scan(DWORD workerTid) {
    ScanSnapshot snap;
    const DWORD pid = GetCurrentProcessId();

    LARGE_INTEGER nowQpc{};
    QueryPerformanceCounter(&nowQpc);
    double wall100ns = 0.0;
    if (m_hasPrevQpc && m_qpcFreq.QuadPart > 0) {
        wall100ns = static_cast<double>(nowQpc.QuadPart - m_prevQpc.QuadPart) * 10000000.0 /
                    static_cast<double>(m_qpcFreq.QuadPart);
    }
    m_prevQpc = nowQpc;
    m_hasPrevQpc = true;

    HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (hSnap == INVALID_HANDLE_VALUE) {
        return snap;
    }

    std::set<DWORD> seenTids;
    std::set<uint32_t> distinctSingleCores;
    std::vector<ThreadInfo> allThreads;

    THREADENTRY32 te{};
    te.dwSize = sizeof(te);
    if (Thread32First(hSnap, &te)) {
        do {
            if (te.dwSize < offsetof(THREADENTRY32, th32OwnerProcessID) + sizeof(te.th32OwnerProcessID)) {
                continue;
            }
            if (te.th32OwnerProcessID != pid || te.th32ThreadID == workerTid) {
                continue;
            }

            const DWORD tid = te.th32ThreadID;
            seenTids.insert(tid);
            snap.aliveTids.push_back(tid);

            auto it = m_cache.find(tid);
            if (it == m_cache.end()) {
                HANDLE hThread = OpenThread(
                    THREAD_QUERY_INFORMATION | THREAD_SET_INFORMATION,
                    FALSE,
                    tid);
                if (hThread == nullptr) {
                    hThread = OpenThread(THREAD_QUERY_LIMITED_INFORMATION | THREAD_SET_INFORMATION, FALSE, tid);
                }
                if (hThread == nullptr) {
                    continue;
                }
                CachedThread ct;
                ct.handle = hThread;
                FILETIME c{}, e{}, k{}, u{};
                if (GetThreadTimes(hThread, &c, &e, &k, &u)) {
                    ct.prevCpu100ns = FileTimeToUInt64(k) + FileTimeToUInt64(u);
                }
                it = m_cache.emplace(tid, ct).first;
            }

            HANDLE hThread = it->second.handle;

            double load = 0.0;
            FILETIME c{}, e{}, k{}, u{};
            if (GetThreadTimes(hThread, &c, &e, &k, &u)) {
                uint64_t totalCpu = FileTimeToUInt64(k) + FileTimeToUInt64(u);
                if (wall100ns > 1000.0 && totalCpu >= it->second.prevCpu100ns) {
                    load = static_cast<double>(totalCpu - it->second.prevCpu100ns) / wall100ns;
                }
                it->second.prevCpu100ns = totalCpu;
            }

            ThreadInfo info;
            info.tid = tid;
            info.coreLoad = load;

            GROUP_AFFINITY ga{};
            if (GetThreadGroupAffinity(hThread, &ga)) {
                info.hasAffinity = true;
                info.affinity = ga;
                if (std::popcount(static_cast<uint64_t>(ga.Mask)) == 1) {
                    snap.singleCorePinnedTids.push_back(tid);
                    unsigned long idx = 0;
#ifdef _WIN64
                    _BitScanForward64(&idx, ga.Mask);
#else
                    _BitScanForward(&idx, ga.Mask);
#endif
                    distinctSingleCores.insert((static_cast<uint32_t>(ga.Group) << 8) | static_cast<uint32_t>(idx));
                }
            }

            allThreads.push_back(std::move(info));
        } while (Thread32Next(hSnap, &te));
    }
    CloseHandle(hSnap);

    // Prune exited threads from cache
    for (auto it = m_cache.begin(); it != m_cache.end();) {
        if (!seenTids.contains(it->first)) {
            if (it->second.handle != nullptr) {
                CloseHandle(it->second.handle);
            }
            it = m_cache.erase(it);
        } else {
            ++it;
        }
    }

    snap.distinctSingleCorePinnedCount = static_cast<int>(distinctSingleCores.size());

    // Filter heavy threads (>= 30% of one logical core)
    std::vector<ThreadInfo> heavy;
    for (auto& t : allThreads) {
        if (t.coreLoad >= 0.30) {
            heavy.push_back(std::move(t));
        }
    }

    std::sort(heavy.begin(), heavy.end(), [](const ThreadInfo& a, const ThreadInfo& b) {
        return a.coreLoad > b.coreLoad;
    });
    if (heavy.size() > 8) {
        heavy.resize(8);
    }

    const DWORD mainTid = heavy.empty() ? 0 : FindMainWindowTid(pid);
    PfnGetThreadDescription pfnDesc = ResolveGetThreadDescription();

    for (auto& t : heavy) {
        t.isMainThread = (mainTid != 0 && t.tid == mainTid);
        HANDLE hThread = GetCachedHandle(t.tid);
        if (hThread != nullptr) {
            PROCESSOR_NUMBER pn{};
            if (GetThreadIdealProcessorEx(hThread, &pn)) {
                t.hasIdeal = true;
                t.ideal = pn;
            }
            if (pfnDesc != nullptr) {
                PWSTR desc = nullptr;
                if (SUCCEEDED(pfnDesc(hThread, &desc)) && desc != nullptr) {
                    t.name = WideToUtf8(desc);
                    LocalFree(desc);
                }
            }
        }
    }

    snap.heavyThreads = std::move(heavy);
    return snap;
}

} // namespace cb
