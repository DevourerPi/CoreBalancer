#pragma once
#include <Windows.h>
#include <cstdint>
#include <string>
#include <vector>

namespace cb {

struct LogicalCpu {
    uint16_t group = 0;
    uint8_t index = 0;
    uint32_t cpuSetId = 0;
    uint16_t physicalCoreId = 0;
    uint8_t efficiencyClass = 0;
    uint16_t l3DomainId = 0;
    bool smtSibling = false;
    bool isCore0OrSibling = false;
    bool inProcessMask = false;
};

struct CpuTopology {
    std::vector<LogicalCpu> cpus;
    uint16_t primaryGroup = 0;
    KAFFINITY processGroupMask = 0;
    bool isHybrid = false;
    uint8_t maxEfficiencyClass = 0;
    bool hasAsymmetricL3 = false;
    uint16_t maxL3DomainId = 0;
    bool hasSmt = false;
    bool wow64Truncated = false;

    int physicalCoreCount = 0;
    int pCoreCount = 0;
    int eCoreCount = 0;
    int l3DomainCount = 0;
};

CpuTopology ProbeTopology();
std::string FormatTopologySummary(const CpuTopology& topo);

} // namespace cb
