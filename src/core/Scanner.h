#pragma once
#include <Windows.h>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace cb {

struct ThreadInfo {
    DWORD tid = 0;
    double coreLoad = 0.0; // 1.0 = 100% of one logical processor
    bool isMainThread = false;
    bool hasAffinity = false;
    GROUP_AFFINITY affinity{};
    bool hasIdeal = false;
    PROCESSOR_NUMBER ideal{};
    std::string name;
};

struct ScanSnapshot {
    std::vector<ThreadInfo> heavyThreads;
    std::vector<DWORD> aliveTids;
    std::vector<DWORD> singleCorePinnedTids;
    int distinctSingleCorePinnedCount = 0;
};

class ThreadScanner {
public:
    ThreadScanner();
    ~ThreadScanner();

    ThreadScanner(const ThreadScanner&) = delete;
    ThreadScanner& operator=(const ThreadScanner&) = delete;

    ScanSnapshot Scan(DWORD workerTid);
    HANDLE GetCachedHandle(DWORD tid) const;

private:
    struct CachedThread {
        HANDLE handle = nullptr;
        uint64_t prevCpu100ns = 0;
    };

    std::unordered_map<DWORD, CachedThread> m_cache;
    LARGE_INTEGER m_qpcFreq{};
    LARGE_INTEGER m_prevQpc{};
    bool m_hasPrevQpc = false;
};

} // namespace cb
