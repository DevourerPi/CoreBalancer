#include "Topology.h"

#include <algorithm>
#include <bit>
#include <limits>
#include <map>
#include <set>
#include <sstream>

namespace cb {

namespace {

bool QueryLogicalProcInfo(LOGICAL_PROCESSOR_RELATIONSHIP rel, std::vector<BYTE>& buf) {
    DWORD size = 0;
    GetLogicalProcessorInformationEx(rel, nullptr, &size);
    if (size == 0 || GetLastError() != ERROR_INSUFFICIENT_BUFFER) {
        return false;
    }
    buf.resize(size);
    return GetLogicalProcessorInformationEx(
        rel,
        reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buf.data()),
        &size) != FALSE;
}

uint64_t LpKey(uint16_t group, uint8_t index) {
    return (static_cast<uint64_t>(group) << 8) | index;
}

} // namespace

CpuTopology ProbeTopology() {
    CpuTopology topo;

    HANDLE hProcess = GetCurrentProcess();
    DWORD_PTR procMask = 0;
    DWORD_PTR sysMask = 0;
    if (GetProcessAffinityMask(hProcess, &procMask, &sysMask)) {
        topo.processGroupMask = static_cast<KAFFINITY>(procMask);
    }

    USHORT groupCount = 0;
    GetProcessGroupAffinity(hProcess, &groupCount, nullptr);
    if (groupCount > 0) {
        std::vector<USHORT> groups(groupCount);
        if (GetProcessGroupAffinity(hProcess, &groupCount, groups.data()) && groupCount > 0) {
            topo.primaryGroup = groups[0];
        }
    }

    BOOL isWow64 = FALSE;
    IsWow64Process(hProcess, &isWow64);

    // 1. RelationProcessorCore: physical cores, SMT, EfficiencyClass
    std::vector<BYTE> coreBuf;
    std::map<uint64_t, LogicalCpu> cpuMap;
    uint16_t nextCoreId = 0;
    uint8_t minEff = std::numeric_limits<uint8_t>::max();
    uint8_t maxEff = 0;
    int totalSystemLps = 0;

    if (QueryLogicalProcInfo(RelationProcessorCore, coreBuf)) {
        size_t offset = 0;
        while (offset < coreBuf.size()) {
            auto* info = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(coreBuf.data() + offset);
            if (info->Relationship == RelationProcessorCore) {
                const uint16_t coreId = nextCoreId++;
                const uint8_t eff = info->Processor.EfficiencyClass;
                minEff = std::min(minEff, eff);
                maxEff = std::max(maxEff, eff);

                std::vector<std::pair<uint16_t, uint8_t>> coreLps;
                for (WORD g = 0; g < info->Processor.GroupCount; ++g) {
                    const GROUP_AFFINITY& gm = info->Processor.GroupMask[g];
                    const int maxBits = static_cast<int>(sizeof(KAFFINITY) * 8);
                    for (int bit = 0; bit < maxBits; ++bit) {
                        if (gm.Mask & (static_cast<KAFFINITY>(1) << bit)) {
                            coreLps.emplace_back(gm.Group, static_cast<uint8_t>(bit));
                        }
                    }
                }

                if (coreLps.size() > 1) {
                    topo.hasSmt = true;
                }

                for (size_t i = 0; i < coreLps.size(); ++i) {
                    LogicalCpu cpu;
                    cpu.group = coreLps[i].first;
                    cpu.index = coreLps[i].second;
                    cpu.physicalCoreId = coreId;
                    cpu.efficiencyClass = eff;
                    cpu.smtSibling = (i > 0);
                    cpu.inProcessMask = (cpu.group == topo.primaryGroup) &&
                                        (cpu.index < sizeof(KAFFINITY) * 8) &&
                                        ((topo.processGroupMask & (static_cast<KAFFINITY>(1) << cpu.index)) != 0);
                    cpuMap[LpKey(cpu.group, cpu.index)] = cpu;
                    ++totalSystemLps;
                }
            }
            offset += info->Size;
        }
    }

    topo.physicalCoreCount = static_cast<int>(nextCoreId);
    if (nextCoreId > 0 && maxEff > minEff) {
        topo.isHybrid = true;
        topo.maxEfficiencyClass = maxEff;
    } else {
        topo.isHybrid = false;
        topo.maxEfficiencyClass = maxEff;
    }

    if (isWow64 != FALSE) {
        SYSTEM_INFO si{};
        GetNativeSystemInfo(&si);
        if (si.dwNumberOfProcessors > 32 || totalSystemLps > 32) {
            topo.wow64Truncated = true;
        }
    }

    // Count P/E physical cores
    if (topo.isHybrid) {
        std::set<uint16_t> pCores;
        std::set<uint16_t> eCores;
        for (const auto& [k, cpu] : cpuMap) {
            if (cpu.efficiencyClass == topo.maxEfficiencyClass) {
                pCores.insert(cpu.physicalCoreId);
            } else {
                eCores.insert(cpu.physicalCoreId);
            }
        }
        topo.pCoreCount = static_cast<int>(pCores.size());
        topo.eCoreCount = static_cast<int>(eCores.size());
    }

    // 2. RelationCache: L3 cache domains
    std::vector<BYTE> cacheBuf;
    if (QueryLogicalProcInfo(RelationCache, cacheBuf)) {
        uint16_t nextL3Id = 0;
        DWORD minL3Size = std::numeric_limits<DWORD>::max();
        DWORD maxL3Size = 0;
        uint16_t maxL3Id = 0;

        size_t offset = 0;
        while (offset < cacheBuf.size()) {
            auto* info = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(cacheBuf.data() + offset);
            if (info->Relationship == RelationCache && info->Cache.Level == 3) {
                const uint16_t l3Id = nextL3Id++;
                const DWORD cacheSize = info->Cache.CacheSize;
                if (cacheSize < minL3Size) {
                    minL3Size = cacheSize;
                }
                if (cacheSize > maxL3Size) {
                    maxL3Size = cacheSize;
                    maxL3Id = l3Id;
                }

                for (WORD g = 0; g < info->Cache.GroupCount; ++g) {
                    const GROUP_AFFINITY& gm = info->Cache.GroupMasks[g];
                    const int maxBits = static_cast<int>(sizeof(KAFFINITY) * 8);
                    for (int bit = 0; bit < maxBits; ++bit) {
                        if (gm.Mask & (static_cast<KAFFINITY>(1) << bit)) {
                            auto it = cpuMap.find(LpKey(gm.Group, static_cast<uint8_t>(bit)));
                            if (it != cpuMap.end()) {
                                it->second.l3DomainId = l3Id;
                            }
                        }
                    }
                }
            }
            offset += info->Size;
        }

        topo.l3DomainCount = static_cast<int>(nextL3Id);
        if (nextL3Id >= 2 && maxL3Size > minL3Size) {
            topo.hasAsymmetricL3 = true;
            topo.maxL3DomainId = maxL3Id;
        }
    }

    // 3. CPU Set IDs
    ULONG cpuSetBufSize = 0;
    GetSystemCpuSetInformation(nullptr, 0, &cpuSetBufSize, hProcess, 0);
    if (cpuSetBufSize > 0) {
        std::vector<BYTE> cpuSetBuf(cpuSetBufSize);
        if (GetSystemCpuSetInformation(reinterpret_cast<PSYSTEM_CPU_SET_INFORMATION>(cpuSetBuf.data()),
                                       cpuSetBufSize, &cpuSetBufSize, hProcess, 0)) {
            size_t offset = 0;
            while (offset < cpuSetBufSize) {
                auto* cs = reinterpret_cast<PSYSTEM_CPU_SET_INFORMATION>(cpuSetBuf.data() + offset);
                if (cs->Size == 0) {
                    break;
                }
                if (cs->Type == CpuSetInformation) {
                    auto it = cpuMap.find(LpKey(cs->CpuSet.Group, cs->CpuSet.LogicalProcessorIndex));
                    if (it != cpuMap.end()) {
                        it->second.cpuSetId = cs->CpuSet.Id;
                    }
                }
                offset += cs->Size;
            }
        }
    }

    // 4. Mark Core 0 and its SMT siblings
    uint16_t core0PhysId = 0;
    bool foundCore0 = false;
    if (auto it = cpuMap.find(LpKey(0, 0)); it != cpuMap.end()) {
        core0PhysId = it->second.physicalCoreId;
        foundCore0 = true;
    }

    topo.cpus.reserve(cpuMap.size());
    for (auto& [k, cpu] : cpuMap) {
        if (foundCore0 && cpu.physicalCoreId == core0PhysId) {
            cpu.isCore0OrSibling = true;
        }
        topo.cpus.push_back(cpu);
    }

    std::sort(topo.cpus.begin(), topo.cpus.end(), [](const LogicalCpu& a, const LogicalCpu& b) {
        if (a.group != b.group) return a.group < b.group;
        return a.index < b.index;
    });

    return topo;
}

std::string FormatTopologySummary(const CpuTopology& topo) {
    std::ostringstream oss;
    if (topo.isHybrid) {
        oss << topo.pCoreCount << "P+" << topo.eCoreCount << "E";
    } else {
        oss << topo.physicalCoreCount << "C";
    }
    oss << (topo.hasSmt ? ", SMT" : ", NoSMT");
    oss << ", " << std::max(1, topo.l3DomainCount) << " L3 domain(s)";
    if (topo.hasAsymmetricL3) {
        oss << " (asymmetric/X3D)";
    }
    oss << ", " << topo.cpus.size() << " LPs";
    if (topo.wow64Truncated) {
        oss << " [WOW64 32-bit affinity mask limit]";
    }
    return oss.str();
}

} // namespace cb
