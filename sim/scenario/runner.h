#ifndef IRR_SIM_SCENARIO_RUNNER_H
#define IRR_SIM_SCENARIO_RUNNER_H

/*
 * Headless scenario runner: builds a deterministic observation timeline from
 * the config's initial physical state and the scenario's timestamped inputs,
 * then evaluates the scenario's assertions against sampled points.
 */

#include <string>
#include <vector>

#include "sim/scenario/config.h"
#include "sim/scenario/scenario.h"

namespace irr {

struct AssertionOutcome {
    std::string kind;
    std::string observation;
    std::string op;
    int64_t value = 0;
    bool passed = false;
    std::string reason;
};

struct RunResult {
    bool ok = false;
    std::string error; /* hard error (unknown observation reference, etc.) */
    std::vector<AssertionOutcome> outcomes;
    std::string reportJson;
};

RunResult runScenario(const Scenario &scenario, const Config &config);

} // namespace irr

#endif
