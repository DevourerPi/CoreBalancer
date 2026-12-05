#pragma once
#include "Config.h"
#include "Scanner.h"
#include "Topology.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace cb {

enum class ActionType {
    Unpin,
    SetIdeal
};

struct PolicyAction {
    ActionType type = ActionType::Unpin;
    DWORD tid = 0;
    std::string threadName;
    bool isMainThread = false;
    GROUP_AFFINITY targetAffinity{};
    PROCESSOR_NUMBER currentIdeal{};
    PROCESSOR_NUMBER targetIdeal{};
    std::string reason;
};

struct ThreadPolicyState {
    uint64_t lastApplyMs = 0;
    bool hasUnpinned = false;
    bool hasSetIdeal = false;
    PROCESSOR_NUMBER lastIdeal{};
    bool revertedSinceApply = false;
    int revertCount = 0;
    bool abandoned = false;
};

struct PolicyState {
    std::unordered_map<DWORD, ThreadPolicyState> threads;
    bool loggedEngineManaged = false;
};

struct PolicyResult {
    std::vector<PolicyAction> actions;
    std::vector<std::string> notices;
    bool bottleneckDetected = false;
};

PolicyResult EvaluatePolicy(
    const Config& cfg,
    const CpuTopology& topo,
    const ScanSnapshot& snapshot,
    PolicyState& state,
    uint64_t nowMs,
    bool commitState);

} // namespace cb
