#include "sim/scenario/runner.h"

#include <algorithm>
#include <map>
#include <sstream>

namespace irr {

namespace {

struct Sample {
    int64_t time_ms;
    std::map<std::string, int64_t> values;
};

bool observationPresent(const Config &cfg, const std::string &name)
{
    return cfg.observations.count(name) != 0;
}

} // namespace

RunResult runScenario(const Scenario &scenario, const Config &config)
{
    RunResult result;

    /* Validate input/assertion observation references. */
    for (const auto &in : scenario.inputs) {
        if (!observationPresent(config, in.observation)) {
            result.error = "input references unknown observation '" + in.observation + "'";
            return result;
        }
    }
    for (const auto &as : scenario.assertions) {
        if (!observationPresent(config, as.observation)) {
            result.error = "assertion references unknown observation '" + as.observation + "'";
            return result;
        }
    }

    /* Build the observation timeline. */
    std::map<std::string, int64_t> current;
    for (const auto &kv : config.observations) {
        current[kv.first] = kv.second.value;
    }

    std::vector<ScenarioInput> inputs = scenario.inputs;
    std::sort(inputs.begin(), inputs.end(),
              [](const ScenarioInput &a, const ScenarioInput &b) { return a.at_ms < b.at_ms; });

    std::vector<Sample> samples;
    samples.push_back({0, current});
    for (const auto &in : inputs) {
        current[in.observation] = in.set;
        samples.push_back({in.at_ms, current});
    }

    /* Evaluate assertions. */
    bool allPassed = true;
    for (const auto &as : scenario.assertions) {
        AssertionOutcome out;
        out.kind = (as.kind == AssertionKind::ALWAYS) ? "always"
                   : (as.kind == AssertionKind::NEVER) ? "never"
                                                       : "eventually_within";
        out.observation = as.observation;
        out.value = as.value;
        switch (as.op) {
        case CmpOp::LT: out.op = "lt"; break;
        case CmpOp::LE: out.op = "le"; break;
        case CmpOp::EQ: out.op = "eq"; break;
        case CmpOp::GE: out.op = "ge"; break;
        case CmpOp::GT: out.op = "gt"; break;
        }

        if (as.kind == AssertionKind::ALWAYS) {
            out.passed = true;
            for (const auto &s : samples) {
                auto it = s.values.find(as.observation);
                if (it == s.values.end() || !applyCmpOp(as.op, it->second, as.value)) {
                    out.passed = false;
                    out.reason = "violated at t=" + std::to_string(s.time_ms) + "ms";
                    break;
                }
            }
        } else if (as.kind == AssertionKind::NEVER) {
            out.passed = true;
            for (const auto &s : samples) {
                auto it = s.values.find(as.observation);
                if (it != s.values.end() && applyCmpOp(as.op, it->second, as.value)) {
                    out.passed = false;
                    out.reason = "violated at t=" + std::to_string(s.time_ms) + "ms";
                    break;
                }
            }
        } else { /* EVENTUALLY_WITHIN */
            out.passed = false;
            for (const auto &s : samples) {
                if (s.time_ms > as.within_ms) {
                    break;
                }
                auto it = s.values.find(as.observation);
                if (it != s.values.end() && applyCmpOp(as.op, it->second, as.value)) {
                    out.passed = true;
                    break;
                }
            }
            if (!out.passed) {
                out.reason = "not satisfied within " + std::to_string(as.within_ms) + "ms";
            }
        }

        if (!out.passed) {
            allPassed = false;
        }
        result.outcomes.push_back(out);
    }

    /* Build the JSON report. */
    std::ostringstream json;
    json << "{\n";
    json << "  \"scenario\": \"" << scenario.id << "\",\n";
    json << "  \"passed\": " << (allPassed ? "true" : "false") << ",\n";
    json << "  \"assertions\": [\n";
    for (size_t i = 0; i < result.outcomes.size(); ++i) {
        const auto &o = result.outcomes[i];
        json << "    {\"kind\":\"" << o.kind << "\","
             << "\"observation\":\"" << o.observation << "\","
             << "\"op\":\"" << o.op << "\","
             << "\"value\":" << o.value << ","
             << "\"passed\":" << (o.passed ? "true" : "false") << ","
             << "\"reason\":\"" << o.reason << "\"}";
        if (i + 1 < result.outcomes.size()) {
            json << ",";
        }
        json << "\n";
    }
    json << "  ]\n";
    json << "}\n";

    result.ok = allPassed;
    result.reportJson = json.str();
    return result;
}

} // namespace irr
