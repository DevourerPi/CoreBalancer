#include "Config.h"
#include "Defaults.h"
#include "Policy.h"
#include "Topology.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

#define CHECK(expr)                                                                 \
    do {                                                                            \
        if (!(expr)) {                                                              \
            std::fprintf(stderr, "CHECK FAILED (%s:%d): %s\n", __FILE__, __LINE__, #expr); \
            std::exit(1);                                                           \
        }                                                                           \
    } while (0)

using namespace cb;

namespace {

CpuTopology MakeHomogeneous8C16T() {
    CpuTopology topo;
    topo.primaryGroup = 0;
    topo.processGroupMask = 0xFFFF;
    topo.isHybrid = false;
    topo.hasAsymmetricL3 = false;
    topo.hasSmt = true;
    topo.physicalCoreCount = 8;
    topo.l3DomainCount = 1;

    for (uint8_t i = 0; i < 16; ++i) {
        LogicalCpu lp;
        lp.group = 0;
        lp.index = i;
        lp.cpuSetId = 256 + i;
        lp.physicalCoreId = i / 2;
        lp.efficiencyClass = 0;
        lp.l3DomainId = 0;
        lp.smtSibling = (i % 2) != 0;
        lp.isCore0OrSibling = (lp.physicalCoreId == 0);
        lp.inProcessMask = true;
        topo.cpus.push_back(lp);
    }
    return topo;
}

CpuTopology MakeHybrid8P16E() {
    CpuTopology topo;
    topo.primaryGroup = 0;
    topo.processGroupMask = 0xFFFFFFFFULL;
    topo.isHybrid = true;
    topo.maxEfficiencyClass = 1;
    topo.hasAsymmetricL3 = false;
    topo.hasSmt = true;
    topo.physicalCoreCount = 24;
    topo.pCoreCount = 8;
    topo.eCoreCount = 16;
    topo.l3DomainCount = 1;

    uint8_t idx = 0;
    for (uint16_t c = 0; c < 8; ++c) {
        for (int s = 0; s < 2; ++s) {
            LogicalCpu lp;
            lp.group = 0;
            lp.index = idx++;
            lp.cpuSetId = 256 + lp.index;
            lp.physicalCoreId = c;
            lp.efficiencyClass = 1;
            lp.smtSibling = (s > 0);
            lp.isCore0OrSibling = (c == 0);
            lp.inProcessMask = true;
            topo.cpus.push_back(lp);
        }
    }
    for (uint16_t c = 8; c < 24; ++c) {
        LogicalCpu lp;
        lp.group = 0;
        lp.index = idx++;
        lp.cpuSetId = 256 + lp.index;
        lp.physicalCoreId = c;
        lp.efficiencyClass = 0;
        lp.smtSibling = false;
        lp.isCore0OrSibling = false;
        lp.inProcessMask = true;
        topo.cpus.push_back(lp);
    }
    return topo;
}

CpuTopology MakeDualCcdX3D() {
    CpuTopology topo;
    topo.primaryGroup = 0;
    topo.processGroupMask = 0xFFFFFFFFULL;
    topo.isHybrid = false;
    topo.hasAsymmetricL3 = true;
    topo.maxL3DomainId = 1; // Put V-Cache on CCD1 to test non-zero domain preference
    topo.hasSmt = true;
    topo.physicalCoreCount = 16;
    topo.l3DomainCount = 2;

    for (uint8_t i = 0; i < 32; ++i) {
        LogicalCpu lp;
        lp.group = 0;
        lp.index = i;
        lp.cpuSetId = 256 + i;
        lp.physicalCoreId = i / 2;
        lp.l3DomainId = (i < 16) ? 0 : 1;
        lp.smtSibling = (i % 2) != 0;
        lp.isCore0OrSibling = (lp.physicalCoreId == 0);
        lp.inProcessMask = true;
        topo.cpus.push_back(lp);
    }
    return topo;
}

ThreadInfo MakeHeavyThread(DWORD tid, double load, KAFFINITY mask, uint8_t idealIdx) {
    ThreadInfo t;
    t.tid = tid;
    t.coreLoad = load;
    t.hasAffinity = true;
    t.affinity.Group = 0;
    t.affinity.Mask = mask;
    t.hasIdeal = true;
    t.ideal.Group = 0;
    t.ideal.Number = idealIdx;
    return t;
}

void TestConfigDefaultsAndParser() {
    Config def = MakeDefaultConfig();
    Config parsedTemplate = ParseIniText(GenerateDefaultIniTemplate());

    CHECK(parsedTemplate.mode == def.mode);
    CHECK(parsedTemplate.startDelaySec == def.startDelaySec);
    CHECK(parsedTemplate.scanIntervalSec == def.scanIntervalSec);
    CHECK(parsedTemplate.enableLog == def.enableLog);
    CHECK(parsedTemplate.unpinCore0 == def.unpinCore0);
    CHECK(parsedTemplate.unpinAnySingleCore == def.unpinAnySingleCore);
    CHECK(parsedTemplate.rebalanceIdealCore == def.rebalanceIdealCore);
    CHECK(parsedTemplate.corePreference == def.corePreference);
    CHECK(parsedTemplate.avoidCore0 == def.avoidCore0);
    CHECK(parsedTemplate.disableEcoQoS == def.disableEcoQoS);
    CHECK(parsedTemplate.priorityLevel == def.priorityLevel);
    CHECK(parsedTemplate.processInclude == def.processInclude);
    CHECK(parsedTemplate.processExclude == def.processExclude);

    const std::string customIni =
        "\xEF\xBB\xBF"
        "[General] ; UTF-8 BOM test\n"
        "Mode = 2 # inline hash comment\n"
        "StartDelaySec = 999\n" // clamped to 300
        "ScanIntervalSec = 0\n" // clamped to 1
        "EnableLog = FALSE\n"
        "[ThreadFix]\n"
        "UnpinCore0 = 0\n"
        "UnpinAnySingleCore = yes\n"
        "RebalanceIdealCore = invalid_bool\n" // falls back to default (true)
        "[Topology]\n"
        "CorePreference = 2\n"
        "AvoidCore0 = 1\n"
        "[Process]\n"
        "DisableEcoQoS = True\n"
        "PriorityLevel = 2\n"
        "ProcessInclude = game*.exe;测试.exe\n"
        "ProcessExclude = *launcher*\n";

    Config c = ParseIniText(customIni);
    CHECK(c.mode == 2);
    CHECK(c.startDelaySec == 300);
    CHECK(c.scanIntervalSec == 1);
    CHECK(c.enableLog == false);
    CHECK(c.unpinCore0 == false);
    CHECK(c.unpinAnySingleCore == true);
    CHECK(c.rebalanceIdealCore == true);
    CHECK(c.corePreference == 2);
    CHECK(c.avoidCore0 == true);
    CHECK(c.disableEcoQoS == true);
    CHECK(c.priorityLevel == 2);
    CHECK(ShouldManageProcess(c, L"Game64.exe") == true);
    CHECK(ShouldManageProcess(c, L"测试.exe") == true);
    CHECK(ShouldManageProcess(c, L"GameLauncher.exe") == false);
    CHECK(ShouldManageProcess(c, L"Other.exe") == false);
}

void TestPolicyHomogeneousUnpinAndContention() {
    Config cfg = MakeDefaultConfig();
    cfg.mode = 2;
    CpuTopology topo = MakeHomogeneous8C16T();
    PolicyState state;

    ScanSnapshot snap;
    snap.aliveTids = { 101, 102 };
    // Thread 101 pinned to Core 0, ideal 0
    snap.heavyThreads.push_back(MakeHeavyThread(101, 0.90, 0x1, 0));
    // Thread 102 unpinned, ideal 2 (phys core 1)
    snap.heavyThreads.push_back(MakeHeavyThread(102, 0.70, 0xFFFF, 2));

    PolicyResult res = EvaluatePolicy(cfg, topo, snap, state, 1000, true);
    CHECK(res.bottleneckDetected == true);
    CHECK(res.actions.size() == 3);
    CHECK(res.actions[0].type == ActionType::Unpin && res.actions[0].tid == 101);
    CHECK(res.actions[0].targetAffinity.Mask == 0xFFFF);
    CHECK(res.actions[1].type == ActionType::SetIdeal && res.actions[1].tid == 101);
    CHECK(res.actions[1].targetIdeal.Number == 2); // moves to phys core 1 (index 2)
    CHECK(res.actions[2].type == ActionType::SetIdeal && res.actions[2].tid == 102);
    CHECK(res.actions[2].targetIdeal.Number == 4); // avoids phys core 1 claimed by 101

    // Fresh state: two threads sharing phys core 1 (index 2 & SMT sibling 3) -> second moved to phys core 2 (index 4)
    PolicyState state2;
    ScanSnapshot snap2;
    snap2.aliveTids = { 101, 102 };
    snap2.heavyThreads.push_back(MakeHeavyThread(101, 0.90, 0xFFFF, 2)); // phys core 1
    snap2.heavyThreads.push_back(MakeHeavyThread(102, 0.70, 0xFFFF, 3)); // phys core 1 SMT sibling

    PolicyResult res2 = EvaluatePolicy(cfg, topo, snap2, state2, 1000, true);
    CHECK(res2.actions.size() == 1);
    CHECK(res2.actions[0].type == ActionType::SetIdeal && res2.actions[0].tid == 102);
    CHECK(res2.actions[0].targetIdeal.Number == 4); // phys core 2 primary LP
}

void TestPolicyHybridAndX3D() {
    Config cfg = MakeDefaultConfig();
    cfg.mode = 2;
    cfg.corePreference = 1;

    // Hybrid: thread with ideal on E-core? If ideal is on Core 0, it must move to a P-core (index < 16), never E-core (>= 16)
    CpuTopology hybrid = MakeHybrid8P16E();
    PolicyState state1;
    ScanSnapshot snap1;
    snap1.aliveTids = { 201 };
    snap1.heavyThreads.push_back(MakeHeavyThread(201, 0.85, 0xFFFFFFFFULL, 0));
    PolicyResult r1 = EvaluatePolicy(cfg, hybrid, snap1, state1, 1000, true);
    CHECK(r1.actions.size() == 1);
    CHECK(r1.actions[0].targetIdeal.Number >= 2 && r1.actions[0].targetIdeal.Number < 16);

    // X3D dual-CCD: V-Cache is on L3 domain 1 (indices 16..31)
    cfg.corePreference = 2;
    CpuTopology x3d = MakeDualCcdX3D();
    PolicyState state2;
    ScanSnapshot snap2;
    snap2.aliveTids = { 301 };
    snap2.heavyThreads.push_back(MakeHeavyThread(301, 0.85, 0xFFFFFFFFULL, 0));
    PolicyResult r2 = EvaluatePolicy(cfg, x3d, snap2, state2, 1000, true);
    CHECK(r2.actions.size() == 1);
    CHECK(r2.actions[0].targetIdeal.Number >= 16);
}

void TestPolicyEngineManagedAndFightBack() {
    Config cfg = MakeDefaultConfig();
    cfg.mode = 2;
    CpuTopology topo = MakeHomogeneous8C16T();

    // 1. Engine-managed 1-to-1 worker pool: 4 distinct single-core pinned threads -> Unpin skipped
    {
        PolicyState state;
        ScanSnapshot snap;
        snap.aliveTids = { 1, 2, 3, 4 };
        snap.singleCorePinnedTids = { 1, 2, 3, 4 };
        snap.distinctSingleCorePinnedCount = 4;
        snap.heavyThreads.push_back(MakeHeavyThread(1, 0.80, 0x1, 0));
        snap.heavyThreads.push_back(MakeHeavyThread(2, 0.80, 0x2, 1));
        PolicyResult res = EvaluatePolicy(cfg, topo, snap, state, 1000, true);
        for (const auto& act : res.actions) {
            CHECK(act.type != ActionType::Unpin);
        }
        CHECK(!res.notices.empty());
    }

    // 2. Cooldown + fight-back deduplication
    {
        PolicyState state;
        ScanSnapshot pinnedSnap;
        pinnedSnap.aliveTids = { 500 };
        pinnedSnap.singleCorePinnedTids = { 500 };
        pinnedSnap.distinctSingleCorePinnedCount = 1;
        pinnedSnap.heavyThreads.push_back(MakeHeavyThread(500, 0.90, 0x1, 0));

        // Apply #1 at t = 1000
        PolicyResult r1 = EvaluatePolicy(cfg, topo, pinnedSnap, state, 1000, true);
        CHECK(!r1.actions.empty());

        // Engine reverts immediately; scans within 30s cooldown must NOT double-count revertCount
        EvaluatePolicy(cfg, topo, pinnedSnap, state, 3000, true);
        EvaluatePolicy(cfg, topo, pinnedSnap, state, 5000, true);
        CHECK(state.threads[500].revertCount == 1);
        CHECK(state.threads[500].abandoned == false);

        // Apply #2 at t = 35000
        PolicyResult r2 = EvaluatePolicy(cfg, topo, pinnedSnap, state, 35000, true);
        CHECK(!r2.actions.empty());
        // Revert #2 observed at t = 37000
        EvaluatePolicy(cfg, topo, pinnedSnap, state, 37000, true);
        CHECK(state.threads[500].revertCount == 2);

        // Apply #3 at t = 70000
        PolicyResult r3 = EvaluatePolicy(cfg, topo, pinnedSnap, state, 70000, true);
        CHECK(!r3.actions.empty());
        // Revert #3 observed at t = 72000 -> abandoned!
        PolicyResult r4 = EvaluatePolicy(cfg, topo, pinnedSnap, state, 72000, true);
        CHECK(state.threads[500].revertCount == 3);
        CHECK(state.threads[500].abandoned == true);
        CHECK(r4.actions.empty());
        CHECK(!r4.notices.empty());

        // Even after cooldown, abandoned thread gets zero actions
        PolicyResult r5 = EvaluatePolicy(cfg, topo, pinnedSnap, state, 200000, true);
        CHECK(r5.actions.empty());
    }
}

} // namespace

int main() {
    TestConfigDefaultsAndParser();
    TestPolicyHomogeneousUnpinAndContention();
    TestPolicyHybridAndX3D();
    TestPolicyEngineManagedAndFightBack();
    std::printf("CoreBalancerTests: ALL PASSED\n");
    return 0;
}
