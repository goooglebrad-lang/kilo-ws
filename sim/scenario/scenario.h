#ifndef IRR_SIM_SCENARIO_SCENARIO_H
#define IRR_SIM_SCENARIO_SCENARIO_H

/*
 * Versioned YAML scenario schema (host-only).
 *
 * A scenario references a configuration fixture, lists timestamped external
 * inputs (which set named observations) and declares assertions. Time is given
 * in milliseconds relative to the run start; assertions use `always`, `never`
 * and `eventually_within` with explicit comparison operators.
 */

#include <cstdint>
#include <string>
#include <vector>

namespace irr {

enum class CmpOp { LT, LE, EQ, GE, GT };

bool parseCmpOp(const std::string &s, CmpOp &op);
bool applyCmpOp(CmpOp op, int64_t a, int64_t b);

struct ScenarioInput {
    int64_t at_ms = 0;
    std::string observation;
    int64_t set = 0;
};

enum class AssertionKind { ALWAYS, NEVER, EVENTUALLY_WITHIN };

struct Assertion {
    AssertionKind kind = AssertionKind::ALWAYS;
    std::string observation;
    CmpOp op = CmpOp::EQ;
    int64_t value = 0;
    int64_t within_ms = 0; /* EVENTUALLY_WITHIN only */
};

struct Scenario {
    int schema = 0;
    std::string id;
    std::string config; /* fixture name resolved against the config dir */
    uint64_t seed = 0;
    int64_t duration_ms = 0;
    std::vector<ScenarioInput> inputs;
    std::vector<Assertion> assertions;
};

struct ScenarioResult {
    bool ok = false;
    std::string error;
    Scenario scenario;
};

ScenarioResult parseScenario(const std::string &yamlText, const std::string &sourceName);

} // namespace irr

#endif
