#include "Policy.h"

#include <algorithm>
#include <bit>
#include <set>
#include <sstream>
#include <tuple>

namespace cb {

namespace {

const LogicalCpu* FindLp(const CpuTopology& topo, uint16_t group, uint8_t index) {
    for (const auto& lp : topo.cpus) {
        if (lp.group == group && lp.index == index) {
            return &lp;
        }
    }
    return nullptr;
}

bool GetSinglePinnedLp(const GROUP_AFFINITY& ga, uint16_t& outGroup, uint8_t& outIndex) {
    if (std::popcount(static_cast<uint64_t>(ga.Mask)) != 1) {
        return false;
    }
    outGroup = ga.Group;
    for (uint8_t i = 0; i < sizeof(KAFFINITY) * 8; ++i) {
        if (ga.Mask & (static_cast<KAFFINITY>(1) << i)) {
            outIndex = i;
            return true;
        }
    }
    return false;
}

bool IsLpAllowed(const GROUP_AFFINITY& ga, const LogicalCpu& lp) {
    if (lp.group != ga.Group) {
        return false;
    }
    if (lp.index >= sizeof(KAFFINITY) * 8) {
        return false;
    }
    return (ga.Mask & (static_cast<KAFFINITY>(1) << lp.index)) != 0;
}

} // namespace

PolicyResult EvaluatePolicy(
    const Config& cfg,
    const CpuTopology& topo,
    const ScanSnapshot& snapshot,
    PolicyState& state,
    uint64_t nowMs,
    bool commitState)
{
    PolicyResult result;

    // Prune exited threads from policy state
    if (!snapshot.aliveTids.empty()) {
        std::set<DWORD> alive(snapshot.aliveTids.begin(), snapshot.aliveTids.end());
        for (auto it = state.threads.begin(); it != state.threads.end();) {
            if (!alive.contains(it->first)) {
                it = state.threads.erase(it);
            } else {
                ++it;
            }
        }
    }

    const bool hasEngineManagedPool = (snapshot.distinctSingleCorePinnedCount >= 3);
    std::set<DWORD> engineManagedSet;
    if (hasEngineManagedPool) {
        engineManagedSet.insert(snapshot.singleCorePinnedTids.begin(), snapshot.singleCorePinnedTids.end());
        if (!state.loggedEngineManaged) {
            result.notices.push_back(
                "Engine-managed 1-to-1 worker pinning detected (" +
                std::to_string(snapshot.distinctSingleCorePinnedCount) +
                " distinct cores); skipping Unpin for those threads.");
            if (commitState) {
                state.loggedEngineManaged = true;
            }
        }
    }

    // Track physical cores claimed by heavier threads during this scan
    std::set<uint16_t> claimedPhysCores;
    const bool processMaskHasMulti = (std::popcount(static_cast<uint64_t>(topo.processGroupMask)) > 1);

    for (const auto& t : snapshot.heavyThreads) {
        if (result.actions.size() >= 4) {
            break;
        }

        ThreadPolicyState& tState = state.threads[t.tid];

        uint16_t pinnedGroup = 0;
        uint8_t pinnedIdx = 0;
        const bool isSinglePinned = t.hasAffinity && GetSinglePinnedLp(t.affinity, pinnedGroup, pinnedIdx);
        const bool isEngineManaged = isSinglePinned && engineManagedSet.contains(t.tid);

        const LogicalCpu* curIdealLp = t.hasIdeal ? FindLp(topo, t.ideal.Group, t.ideal.Number) : nullptr;
        const bool idealOnCore0 = (curIdealLp != nullptr && curIdealLp->isCore0OrSibling);

        // Revert detection (Mode 2 only)
        if (commitState && !tState.abandoned && !tState.revertedSinceApply && tState.lastApplyMs != 0) {
            bool reverted = false;
            if (tState.hasUnpinned && isSinglePinned) {
                reverted = true;
            }
            if (tState.hasSetIdeal && curIdealLp != nullptr) {
                const LogicalCpu* targetLp = FindLp(topo, tState.lastIdeal.Group, tState.lastIdeal.Number);
                if (targetLp != nullptr && !targetLp->isCore0OrSibling && curIdealLp->isCore0OrSibling) {
                    reverted = true;
                }
            }
            if (reverted) {
                tState.revertCount++;
                tState.revertedSinceApply = true;
                if (tState.revertCount >= 3) {
                    tState.abandoned = true;
                    std::ostringstream oss;
                    oss << "TID " << t.tid;
                    if (!t.name.empty()) oss << " \"" << t.name << "\"";
                    oss << " engine fights back (reverted 3 times); abandoning thread.";
                    result.notices.push_back(oss.str());
                }
            }
        }

        // Check cooldown / abandonment in Auto mode
        bool onCooldownOrAbandoned = false;
        if (commitState) {
            if (tState.abandoned || (tState.lastApplyMs != 0 && (nowMs - tState.lastApplyMs) < 30000ULL)) {
                onCooldownOrAbandoned = true;
            }
        }

        bool queuedUnpin = false;
        GROUP_AFFINITY effectiveAffinity = t.affinity;

        // Rule A: Unpin
        if (!onCooldownOrAbandoned &&
            (cfg.unpinCore0 || cfg.unpinAnySingleCore) &&
            isSinglePinned &&
            !isEngineManaged &&
            pinnedGroup == topo.primaryGroup &&
            processMaskHasMulti)
        {
            const bool isCore0 = (pinnedGroup == 0 && pinnedIdx == 0);
            if (cfg.unpinAnySingleCore || isCore0) {
                PolicyAction act;
                act.type = ActionType::Unpin;
                act.tid = t.tid;
                act.threadName = t.name;
                act.isMainThread = t.isMainThread;
                act.targetAffinity.Group = topo.primaryGroup;
                act.targetAffinity.Mask = topo.processGroupMask;
                act.reason = isCore0 ? "hard-pinned to Core 0" : "hard-pinned to single core";
                result.actions.push_back(std::move(act));

                if (isCore0) {
                    result.bottleneckDetected = true;
                }
                queuedUnpin = true;
                effectiveAffinity.Group = topo.primaryGroup;
                effectiveAffinity.Mask = topo.processGroupMask;

                if (commitState) {
                    tState.lastApplyMs = nowMs;
                    tState.hasUnpinned = true;
                    tState.revertedSinceApply = false;
                }
            }
        }

        if (result.actions.size() >= 4) {
            break;
        }

        // Rule B: RebalanceIdealCore
        bool idealAlreadyClaimed = (curIdealLp != nullptr && claimedPhysCores.contains(curIdealLp->physicalCoreId));
        bool needsIdealRebalance = cfg.rebalanceIdealCore && t.hasIdeal && (idealOnCore0 || idealAlreadyClaimed);

        if (!onCooldownOrAbandoned && needsIdealRebalance && (queuedUnpin || !isSinglePinned)) {
            if (!t.hasAffinity && !queuedUnpin) {
                effectiveAffinity.Group = topo.primaryGroup;
                effectiveAffinity.Mask = topo.processGroupMask;
            }

            const LogicalCpu* bestLp = nullptr;
            std::tuple<int, int, int, int, int, int> bestScore{ -1, -1, -1, -1, -1, -1 };

            for (const auto& lp : topo.cpus) {
                if (!IsLpAllowed(effectiveAffinity, lp)) {
                    continue;
                }

                int notCore0 = lp.isCore0OrSibling ? 0 : 1;

                int prefMatch = 0;
                if (cfg.corePreference == 1 || (cfg.corePreference == 0 && topo.isHybrid)) {
                    prefMatch = (lp.efficiencyClass == topo.maxEfficiencyClass) ? 1 : 0;
                } else if (cfg.corePreference == 2 || (cfg.corePreference == 0 && topo.hasAsymmetricL3)) {
                    prefMatch = (lp.l3DomainId == topo.maxL3DomainId) ? 1 : 0;
                }

                int unclaimed = claimedPhysCores.contains(lp.physicalCoreId) ? 0 : 1;
                int primarySmt = lp.smtSibling ? 0 : 1;
                int negGroup = -static_cast<int>(lp.group);
                int negIndex = -static_cast<int>(lp.index);

                auto score = std::make_tuple(notCore0, prefMatch, unclaimed, primarySmt, negGroup, negIndex);
                if (bestLp == nullptr || score > bestScore) {
                    bestLp = &lp;
                    bestScore = score;
                }
            }

            if (bestLp != nullptr) {
                claimedPhysCores.insert(bestLp->physicalCoreId);

                if (bestLp->group != t.ideal.Group || bestLp->index != t.ideal.Number) {
                    PolicyAction act;
                    act.type = ActionType::SetIdeal;
                    act.tid = t.tid;
                    act.threadName = t.name;
                    act.isMainThread = t.isMainThread;
                    act.currentIdeal = t.ideal;
                    act.targetIdeal.Group = bestLp->group;
                    act.targetIdeal.Number = bestLp->index;
                    act.targetIdeal.Reserved = 0;
                    act.reason = idealOnCore0 ? "ideal on Core 0" : "ideal core contention";
                    result.actions.push_back(std::move(act));

                    if (idealOnCore0) {
                        result.bottleneckDetected = true;
                    }

                    if (commitState) {
                        tState.lastApplyMs = nowMs;
                        tState.hasSetIdeal = true;
                        tState.lastIdeal = act.targetIdeal;
                        tState.revertedSinceApply = false;
                    }
                }
            }
        } else if (curIdealLp != nullptr) {
            claimedPhysCores.insert(curIdealLp->physicalCoreId);
        }
    }

    return result;
}

} // namespace cb
