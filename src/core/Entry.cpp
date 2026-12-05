#include "Entry.h"
#include "Apply.h"
#include "Config.h"
#include "Log.h"
#include "Policy.h"
#include "Scanner.h"
#include "Topology.h"

#include <Windows.h>
#include <bit>
#include <iomanip>
#include <sstream>
#include <string>

namespace cb {

namespace {

struct WorkerContext {
    HMODULE hSelf = nullptr;
    const char* frontendTag = "unknown";
};

INIT_ONCE g_startInitOnce = INIT_ONCE_STATIC_INIT;

std::string FormatObserveSignature(const PolicyResult& res) {
    std::ostringstream oss;
    oss << res.bottleneckDetected << '|';
    for (const auto& a : res.actions) {
        oss << static_cast<int>(a.type) << ':' << a.tid << ':' << static_cast<int>(a.targetIdeal.Number) << ';';
    }
    return oss.str();
}

void LogHeavyThreads(const ScanSnapshot& snap) {
    for (const auto& t : snap.heavyThreads) {
        std::ostringstream oss;
        oss << "TID " << t.tid;
        if (!t.name.empty()) {
            oss << " \"" << t.name << "\"";
        }
        if (t.isMainThread) {
            oss << " (main)";
        }
        oss << " " << std::fixed << std::setprecision(0) << (t.coreLoad * 100.0) << "%";

        if (t.hasAffinity) {
            int bits = std::popcount(static_cast<uint64_t>(t.affinity.Mask));
            if (bits == 1) {
                unsigned long idx = 0;
#ifdef _WIN64
                _BitScanForward64(&idx, t.affinity.Mask);
#else
                _BitScanForward(&idx, t.affinity.Mask);
#endif
                oss << " | affinity: CPU" << idx << " only";
            } else {
                oss << " | affinity: 0x" << std::hex << t.affinity.Mask << std::dec;
            }
        }
        if (t.hasIdeal) {
            oss << " | ideal: " << static_cast<int>(t.ideal.Number);
        }
        Log::Write("Heavy", oss.str());
    }
}

void RunWorkerBody(WorkerContext* ctx) {
    const HMODULE hSelf = ctx->hSelf;
    const char* frontendTag = ctx->frontendTag;
    delete ctx;

    const DWORD pid = GetCurrentProcessId();
    std::wstring eventName = std::wstring(L"Local\\") + CB_BRAND_W + L"_PID_" + std::to_wstring(pid);
    HANDLE hSingleInstance = CreateEventW(nullptr, TRUE, FALSE, eventName.c_str());
    if (hSingleInstance != nullptr && GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(hSingleInstance);
        return;
    }

    const ConfigLoadResult cfgRes = LoadOrCreateConfig(hSelf);
    const Config& cfg = cfgRes.config;
    if (cfg.mode == 0) {
        return;
    }

    const std::wstring exeName = GetExecutableNameW();
    if (!ShouldManageProcess(cfg, exeName)) {
        return;
    }

    if (cfg.enableLog) {
        Log::Initialize(hSelf);
    }

#ifdef _WIN64
    constexpr const char* kArch = "x64";
#else
    constexpr const char* kArch = "x86";
#endif

    {
        std::ostringstream oss;
        oss << CB_BRAND_A << " v1.0 (" << kArch << ", " << frontendTag << ") | PID " << pid
            << " | Game: " << WideToUtf8(exeName);
        Log::Write("Init", oss.str());
    }
    {
        std::ostringstream oss;
        oss << "Config: " << (cfgRes.loadedPath.empty() ? "(default in-memory)" : WideToUtf8(cfgRes.loadedPath))
            << (cfgRes.generatedTemplate ? " [generated]" : "")
            << " (Mode=" << cfg.mode << (cfg.mode == 1 ? " Observe" : " Auto") << ")";
        Log::Write("Init", oss.str());
    }

    if (cfg.startDelaySec > 0) {
        Sleep(static_cast<DWORD>(cfg.startDelaySec) * 1000UL);
    }

    const CpuTopology topo = ProbeTopology();
    Log::Write("Topology", FormatTopologySummary(topo));

    if (cfg.mode == 2) {
        ApplyOneShotProcessOptions(cfg, topo);
    }

    ThreadScanner scanner;
    PolicyState policyState;
    const DWORD workerTid = GetCurrentThreadId();
    std::string lastObserveSig;
    ULONGLONG lastObserveLogMs = 0;

    for (;;) {
        const ScanSnapshot snap = scanner.Scan(workerTid);
        const ULONGLONG nowMs = GetTickCount64();
        const bool isAuto = (cfg.mode == 2);

        const PolicyResult res = EvaluatePolicy(cfg, topo, snap, policyState, nowMs, isAuto);

        for (const auto& notice : res.notices) {
            Log::Write("Notice", notice);
        }

        if (!isAuto) {
            std::string sig = FormatObserveSignature(res);
            if (!res.actions.empty() && (sig != lastObserveSig || (nowMs - lastObserveLogMs) >= 60000ULL)) {
                LogHeavyThreads(snap);
                for (const auto& act : res.actions) {
                    std::ostringstream oss;
                    if (act.type == ActionType::Unpin) {
                        oss << "Unpin TID " << act.tid;
                        if (!act.threadName.empty()) oss << " \"" << act.threadName << "\"";
                        oss << " -> mask 0x" << std::hex << act.targetAffinity.Mask << std::dec;
                    } else {
                        oss << "SetIdeal TID " << act.tid;
                        if (!act.threadName.empty()) oss << " \"" << act.threadName << "\"";
                        oss << ": " << static_cast<int>(act.currentIdeal.Number)
                            << " -> " << static_cast<int>(act.targetIdeal.Number);
                    }
                    oss << " (" << act.reason << ")";
                    Log::Write("Would", oss.str());
                }
                if (res.bottleneckDetected) {
                    Log::Write("Verdict", std::string("Core 0 bottleneck pattern DETECTED. Change Mode = 2 in ") + CB_BRAND_A + ".ini to fix.");
                }
                lastObserveSig = std::move(sig);
                lastObserveLogMs = nowMs;
            }
        } else {
            if (!res.actions.empty()) {
                ExecuteThreadActions(res.actions, scanner);
            }
        }

        Sleep(static_cast<DWORD>(cfg.scanIntervalSec) * 1000UL);
    }
}

void RunWorkerSafeCpp(WorkerContext* ctx) {
    try {
        RunWorkerBody(ctx);
    } catch (...) {
        Log::Write("Fatal", "Unhandled C++ exception in worker thread; stopping.");
    }
}

DWORD WINAPI WorkerThreadProc(LPVOID lpParam) {
    auto* ctx = static_cast<WorkerContext*>(lpParam);
    __try {
        RunWorkerSafeCpp(ctx);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        Log::Write("Fatal", "Unhandled SEH exception in worker thread; stopping.");
    }
    return 0;
}

} // namespace

void StartOnce(HMODULE hSelf, const char* frontendTag) {
    auto* ctx = new WorkerContext{ hSelf, frontendTag };
    BOOL pending = FALSE;
    InitOnceBeginInitialize(&g_startInitOnce, 0, &pending, nullptr);
    if (pending) {
        HMODULE hPinned = nullptr;
        GetModuleHandleExW(
            GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
            reinterpret_cast<LPCWSTR>(&StartOnce),
            &hPinned);

        HANDLE hThread = CreateThread(nullptr, 0, WorkerThreadProc, ctx, 0, nullptr);
        if (hThread != nullptr) {
            CloseHandle(hThread);
        } else {
            delete ctx;
        }
        InitOnceComplete(&g_startInitOnce, 0, nullptr);
    } else {
        delete ctx;
    }
}

} // namespace cb
