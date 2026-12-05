#pragma once
#include "Config.h"
#include "Policy.h"
#include "Scanner.h"
#include "Topology.h"

#include <vector>

namespace cb {

void ApplyOneShotProcessOptions(const Config& cfg, const CpuTopology& topo);
void ExecuteThreadActions(const std::vector<PolicyAction>& actions, const ThreadScanner& scanner);

} // namespace cb
