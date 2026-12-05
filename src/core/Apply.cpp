#include "Apply.h"
#include "Log.h"

#include <Windows.h>
#include <sstream>
#include <vector>

#ifndef PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION
#define PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION 0x4
#endif

namespace cb {

void ApplyOneShotProcessOptions(const Config& cfg, const CpuTopology& topo) {
    HANDLE hProcess = GetCurrentProcess();

    // 1. Topology soft preference via Windows CPU Sets
    if (cfg.corePreference != 0 || cfg.avoidCore0) {
        std::vector<const LogicalCpu*> candidates;
        for (const auto& lp : topo.cpus) {
            if (lp.cpuSetId == 0) {
                continue;
            }
            if (cfg.corePreference == 1 && topo.isHybrid && lp.efficiencyClass != topo.maxEfficiencyClass) {
                continue;
            }
            if (cfg.corePreference == 2 && topo.hasAsymmetricL3 && lp.l3DomainId != topo.maxL3DomainId) {
                continue;
            }
            candidates.push_back(&lp);
        }

        if (cfg.avoidCore0 && !candidates.empty()) {
            std::vector<const LogicalCpu*> filtered;
            for (const auto* lp : candidates) {
                if (!lp->isCore0OrSibling) {
                    filtered.push_back(lp);
                }
            }
            if (filtered.size() >= 4) {
                candidates = std::move(filtered);
            } else {
                Log::Write("Topology", "AvoidCore0 skipped: fewer than 4 logical processors would remain.");
            }
        }

        if (!candidates.empty()) {
            std::vector<ULONG> ids;
            ids.reserve(candidates.size());
            for (const auto* lp : candidates) {
                ids.push_back(lp->cpuSetId);
            }
            if (SetProcessDefaultCpuSets(hProcess, ids.data(), static_cast<ULONG>(ids.size()))) {
                std::ostringstream oss;
                oss << "Applied ProcessDefaultCpuSets (" << ids.size() << " LPs"
                    << ", CorePreference=" << cfg.corePreference
                    << ", AvoidCore0=" << (cfg.avoidCore0 ? "true" : "false") << ")";
                Log::Write("Topology", oss.str());
            } else {
                Log::Write("Topology", "SetProcessDefaultCpuSets failed, error=" + std::to_string(GetLastError()));
            }
        }
    }

    // 2. EcoQoS / Timer Throttling (two separate calls for Win10 compatibility)
    if (cfg.disableEcoQoS) {
        PROCESS_POWER_THROTTLING_STATE state{};
        state.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
        state.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
        state.StateMask = 0;

        if (SetProcessInformation(hProcess, ProcessPowerThrottling, &state, sizeof(state))) {
            Log::Write("Process", "Disabled EcoQoS (EXECUTION_SPEED).");
        } else {
            Log::Write("Process", "Disable EcoQoS (EXECUTION_SPEED) failed, error=" + std::to_string(GetLastError()));
        }

        PROCESS_POWER_THROTTLING_STATE timerState{};
        timerState.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
        timerState.ControlMask = PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION;
        timerState.StateMask = 0;

        if (SetProcessInformation(hProcess, ProcessPowerThrottling, &timerState, sizeof(timerState))) {
            Log::Write("Process", "Disabled background timer throttling (IGNORE_TIMER_RESOLUTION).");
        } else {
            Log::Write("Process", "IGNORE_TIMER_RESOLUTION not supported on this OS (error=" + std::to_string(GetLastError()) + "), continuing.");
        }
    }

    // 3. One-shot process priority
    if (cfg.priorityLevel > 0) {
        DWORD prioClass = NORMAL_PRIORITY_CLASS;
        const char* prioName = "Normal";
        if (cfg.priorityLevel == 1) {
            prioClass = ABOVE_NORMAL_PRIORITY_CLASS;
            prioName = "Above Normal";
        } else if (cfg.priorityLevel == 2) {
            prioClass = HIGH_PRIORITY_CLASS;
            prioName = "High";
        }
        if (SetPriorityClass(hProcess, prioClass)) {
            Log::Write("Process", std::string("Set process priority to ") + prioName + ".");
        } else {
            Log::Write("Process", "SetPriorityClass failed, error=" + std::to_string(GetLastError()));
        }
    }
}

void ExecuteThreadActions(const std::vector<PolicyAction>& actions, const ThreadScanner& scanner) {
    for (const auto& act : actions) {
        HANDLE hThread = scanner.GetCachedHandle(act.tid);
        if (hThread == nullptr) {
            continue;
        }

        std::ostringstream prefix;
        prefix << "TID " << act.tid;
        if (!act.threadName.empty()) {
            prefix << " \"" << act.threadName << "\"";
        }
        if (act.isMainThread) {
            prefix << " (main)";
        }

        if (act.type == ActionType::Unpin) {
            GROUP_AFFINITY prev{};
            if (SetThreadGroupAffinity(hThread, &act.targetAffinity, &prev)) {
                std::ostringstream msg;
                msg << "Unpin " << prefix.str() << " -> mask 0x" << std::hex << act.targetAffinity.Mask
                    << std::dec << " (" << act.reason << ")";
                Log::Write("Applied", msg.str());
            } else {
                Log::Write("Error", "Unpin " + prefix.str() + " failed, error=" + std::to_string(GetLastError()));
            }
        } else if (act.type == ActionType::SetIdeal) {
            PROCESSOR_NUMBER prev{};
            if (SetThreadIdealProcessorEx(hThread, const_cast<PPROCESSOR_NUMBER>(&act.targetIdeal), &prev)) {
                std::ostringstream msg;
                msg << "SetIdeal " << prefix.str() << ": "
                    << static_cast<int>(act.currentIdeal.Number) << " -> "
                    << static_cast<int>(act.targetIdeal.Number)
                    << " (" << act.reason << ")";
                Log::Write("Applied", msg.str());
            } else {
                Log::Write("Error", "SetIdeal " + prefix.str() + " failed, error=" + std::to_string(GetLastError()));
            }
        }
    }
}

} // namespace cb
