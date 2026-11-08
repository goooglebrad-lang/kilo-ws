#ifndef IRR_SIM_SCENARIO_RUNNER_H
#define IRR_SIM_SCENARIO_RUNNER_H

/**
 * @file runner.h
 * @brief Headless scenario runner (host-only).
 *
 * @req SIM-F-002
 *
 * Builds a deterministic observation timeline from the config's initial
 * physical state and the scenario's timestamped inputs, then evaluates the
 * scenario's assertions against sampled points.
 */

#include <string>
#include <vector>

#include "sim/scenario/config.h"
#include "sim/scenario/scenario.h"

namespace irr {

/**
 * @brief Result of evaluating one scenario assertion.
 */
struct AssertionOutcome {
    std::string kind;         /**< assertion kind name */
    std::string observation;  /**< observation the assertion refers to */
    std::string op;           /**< comparison operator name */
    int64_t value = 0;        /**< comparison threshold */
    bool passed = false;      /**< true when the assertion held */
    std::string reason;       /**< failure explanation, empty when passed */
};

/**
 * @brief Outcome of running a scenario.
 */
struct RunResult {
    bool ok = false;                        /**< true when every assertion passed */
    std::string error;                      /**< hard error (unknown observation reference, etc.) */
    std::vector<AssertionOutcome> outcomes; /**< per-assertion results */
    std::string reportJson;                 /**< JSON report text */
};

/**
 * @brief Run a scenario against its configuration fixture.
 *
 * @param scenario  Parsed scenario (duration, actions/inputs, assertions).
 * @param config    Parsed configuration fixture.
 * @return          Run result; @ref RunResult::error is set on a hard error and
 *                  @ref RunResult::ok is true only when every assertion passed.
 *
 * @note A scenario with actions drives the real controller cores through the
 *       scenario runtime on a fixed 1 ms virtual step; otherwise a static
 *       observation timeline is built from the fixture and inputs.
 */
RunResult runScenario(const Scenario &scenario, const Config &config);

} // namespace irr

#endif
