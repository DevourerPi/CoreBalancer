#include <Windows.h>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

std::atomic<bool> g_stop{ false };

void SpinStep() {
    volatile unsigned long long x = 1;
    for (int i = 0; i < 200000; ++i) {
        x = x * 6364136223846793005ULL + 1442695040888963407ULL;
    }
}

DWORD WINAPI WorkerLoop(LPVOID param) {
    int pinCore = static_cast<int>(reinterpret_cast<intptr_t>(param));
    if (pinCore >= 0) {
        SetThreadAffinityMask(GetCurrentThread(), static_cast<DWORD_PTR>(1) << pinCore);
    }
    while (!g_stop.load(std::memory_order_relaxed)) {
        SpinStep();
    }
    return 0;
}

DWORD_PTR GetCurrentAffinityMask() {
    DWORD_PTR oldMask = SetThreadAffinityMask(GetCurrentThread(), 1);
    if (oldMask != 0) {
        SetThreadAffinityMask(GetCurrentThread(), oldMask);
    }
    return oldMask;
}

} // namespace

int wmain(int argc, wchar_t* argv[]) {
    int durationSec = 6;
    bool pinMainCpu0 = false;
    bool lateWorkers = false;
    int repinMs = 0;
    bool engineManaged = false;
    std::wstring loadAsiPath;

    for (int i = 1; i < argc; ++i) {
        if (wcscmp(argv[i], L"--duration") == 0 && i + 1 < argc) {
            durationSec = _wtoi(argv[++i]);
        } else if (wcscmp(argv[i], L"--pin-main-cpu0") == 0) {
            pinMainCpu0 = true;
        } else if (wcscmp(argv[i], L"--late-workers") == 0) {
            lateWorkers = true;
        } else if (wcscmp(argv[i], L"--repin-ms") == 0 && i + 1 < argc) {
            repinMs = _wtoi(argv[++i]);
        } else if (wcscmp(argv[i], L"--engine-managed") == 0) {
            engineManaged = true;
        } else if (wcscmp(argv[i], L"--load-asi") == 0 && i + 1 < argc) {
            loadAsiPath = argv[++i];
        }
    }

    // Exercise version.dll import forwarding
    wchar_t exePath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    DWORD verHandle = 0;
    DWORD verSize = GetFileVersionInfoSizeW(exePath, &verHandle);
    std::printf("FakeGame: GetFileVersionInfoSizeW=%lu\n", verSize);

    if (!loadAsiPath.empty()) {
        HMODULE hAsi = LoadLibraryW(loadAsiPath.c_str());
        std::printf("FakeGame: LoadLibraryW(%ls)=%p\n", loadAsiPath.c_str(), static_cast<void*>(hAsi));
        if (hAsi != nullptr) {
            using PfnInitAsi = void(__cdecl*)();
            auto pfn = reinterpret_cast<PfnInitAsi>(GetProcAddress(hAsi, "InitializeASI"));
            std::printf("FakeGame: InitializeASI=%p\n", reinterpret_cast<void*>(pfn));
            if (pfn != nullptr) {
                pfn();
            }
        }
    }

    if (durationSec <= 0) {
        return 0;
    }

    if (pinMainCpu0) {
        SetThreadAffinityMask(GetCurrentThread(), 1);
    }

    std::vector<HANDLE> workers;
    if (engineManaged) {
        for (int c = 0; c < 4; ++c) {
            HANDLE h = CreateThread(nullptr, 0, WorkerLoop, reinterpret_cast<LPVOID>(static_cast<intptr_t>(c)), 0, nullptr);
            if (h) workers.push_back(h);
        }
    }

    const ULONGLONG startMs = GetTickCount64();
    const ULONGLONG endMs = startMs + static_cast<ULONGLONG>(durationSec) * 1000ULL;
    ULONGLONG lastPrintMs = 0;
    ULONGLONG lastRepinMs = startMs;
    bool spawnedLate = false;

    while (GetTickCount64() < endMs) {
        if (pinMainCpu0) {
            SpinStep();
        } else {
            Sleep(50);
        }

        const ULONGLONG now = GetTickCount64();
        if (lateWorkers && !spawnedLate && (now - startMs) >= static_cast<ULONGLONG>(durationSec) * 500ULL) {
            spawnedLate = true;
            HANDLE h = CreateThread(nullptr, 0, WorkerLoop, reinterpret_cast<LPVOID>(static_cast<intptr_t>(0)), 0, nullptr);
            if (h) workers.push_back(h);
            std::printf("FakeGame: spawned late CPU0 worker\n");
        }

        if (repinMs > 0 && (now - lastRepinMs) >= static_cast<ULONGLONG>(repinMs)) {
            lastRepinMs = now;
            SetThreadAffinityMask(GetCurrentThread(), 1);
        }

        if (now - lastPrintMs >= 1000ULL) {
            lastPrintMs = now;
            PROCESSOR_NUMBER pn{};
            GetCurrentProcessorNumberEx(&pn);
            DWORD_PTR mask = GetCurrentAffinityMask();
            std::printf("FakeGame: t=%llus mainMask=0x%llx currentLP=%u\n",
                        (now - startMs) / 1000ULL,
                        static_cast<unsigned long long>(mask),
                        static_cast<unsigned>(pn.Number));
        }
    }

    g_stop.store(true, std::memory_order_relaxed);
    if (!workers.empty()) {
        WaitForMultipleObjects(static_cast<DWORD>(workers.size()), workers.data(), TRUE, 3000);
        for (HANDLE h : workers) {
            CloseHandle(h);
        }
    }

    std::printf("FakeGame: finalMainMask=0x%llx\n", static_cast<unsigned long long>(GetCurrentAffinityMask()));
    return 0;
}
