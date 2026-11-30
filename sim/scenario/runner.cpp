/**
 * @file runner.cpp
 * @brief Implementation of the headless scenario runner (see runner.h).
 * @req SIM-F-002
 */

#include "sim/scenario/runner.h"

#include <algorithm>
#include <map>
#include <sstream>

#include "sim/scenario/runtime.h"

namespace irr {

namespace {

/**
 * @brief One sampled observation set at a virtual time.
 */
struct Sample {
    int64_t time_ms;                          /**< sample time in milliseconds */
    std::map<std::string, int64_t> values;    /**< observation values at that time */
};

/**
 * @brief Test whether the fixture defines an observation with the given name.
 */
bool observationPresent(const Config &cfg, const std::string &name)
{
    return cfg.observations.count(name) != 0;
}

/**
 * @brief Evaluate every scenario assertion against the sampled timeline.
 *
 */
bool evaluateAssertions(const Scenario &scenario,
                        const std::vector<Sample> &samples,
                        std::vector<AssertionOutcome> &outcomes,
                        bool &allPassed)
{
    allPassed = true;
    for (const auto &as : scenario.assertions) {
        AssertionOutcome out;
        out.kind = (as.kind == AssertionKind::ALWAYS) ? "always"
                   : (as.kind == AssertionKind::NEVER) ? "never"
                   : (as.kind == AssertionKind::EVENTUALLY_WITHIN) ? "eventually_within"
                                                                  : "finally";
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
        } else if (as.kind == AssertionKind::EVENTUALLY_WITHIN) { /* EVENTUALLY_WITHIN */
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
        } else { /* FINALLY: check the value at the end of the run */
            out.passed = false;
            if (!samples.empty()) {
                auto it = samples.back().values.find(as.observation);
                if (it != samples.back().values.end() &&
                    applyCmpOp(as.op, it->second, as.value)) {
                    out.passed = true;
                } else {
                    out.reason = "final value does not satisfy the assertion";
                }
            }
        }

        if (!out.passed) {
            allPassed = false;
        }
        outcomes.push_back(out);
    }
    return allPassed;
}

/**
 * @brief Build the JSON report text for a completed run.
 */
std::string quoted(const std::string &text)
{
    std::string out = "\"";
    static constexpr char hex[] = "0123456789abcdef";
    for (unsigned char c : text) {
        if (c == '"' || c == '\\') { out += '\\'; out += static_cast<char>(c); }
        else if (c < 32) { out += "\\u00"; out += hex[c >> 4]; out += hex[c & 15]; }
        else out += static_cast<char>(c);
    }
    out += '"'; return out;
}

std::string buildReport(const Scenario &scenario, bool ok,
                        const std::vector<AssertionOutcome> &outcomes)
{
    std::ostringstream json;
    json << "{\n";
    json << "  \"scenario\": " << quoted(scenario.id) << ",\n";
    json << "  \"passed\": " << (ok ? "true" : "false") << ",\n";
    json << "  \"assertions\": [\n";
    for (size_t i = 0; i < outcomes.size(); ++i) {
        const auto &o = outcomes[i];
        json << "    {\"kind\":" << quoted(o.kind) << ","
             << "\"observation\":" << quoted(o.observation) << ","
             << "\"op\":" << quoted(o.op) << ","
             << "\"value\":" << o.value << ","
             << "\"passed\":" << (o.passed ? "true" : "false") << ","
             << "\"reason\":" << quoted(o.reason) << "}";
        if (i + 1 < outcomes.size()) {
            json << ",";
        }
        json << "\n";
    }
    json << "  ]\n";
    json << "}\n";
    return json.str();
}

} // namespace

/**
 * @brief Run a scenario against its configuration fixture.
 *
 *                  @ref RunResult::ok is true only when every assertion passed.
 *
 * @note A scenario with actions drives the real controller cores on a fixed
 *       1 ms virtual step; otherwise a static observation timeline is built.
 */
RunResult runScenario(const Scenario &scenario, const Config &config)
{
    RunResult result;

    /* Controller-driven path: a scenario with actions runs the real cores. */
    if (!scenario.actions.empty()) {
        for (const auto &as : scenario.assertions) {
            if (!ScenarioRuntime::knownObservation(as.observation)) {
                result.error =
                    "assertion references unknown observation '" + as.observation + "'";
                return result;
            }
        }
        for (const auto &a : scenario.actions) {
            if (a.type == ActionType::SetSignal && !ScenarioRuntime::knownSignal(a.signal)) {
                result.error = "set references unknown signal '" + a.signal + "'";
                return result;
            }
        }

        ScenarioRuntime rt;
        if (!rt.init(config)) {
            result.error = rt.error();
            return result;
        }

        std::vector<Action> actions = scenario.actions;
        std::stable_sort(actions.begin(), actions.end(),
                         [](const Action &a, const Action &b) { return a.at_ms < b.at_ms; });

        std::vector<Sample> samples;
        size_t ai = 0;
        for (int64_t t = 0; t <= scenario.duration_ms; ++t) {
            while (ai < actions.size() && actions[ai].at_ms == t) {
                if (!rt.apply(actions[ai])) {
                    result.error = rt.error();
                    return result;
                }
                ++ai;
            }
            Sample s;
            s.time_ms = t;
            for (const auto &as : scenario.assertions) {
                int64_t v = 0;
                if (rt.observation(as.observation, v)) {
                    s.values[as.observation] = v;
                }
            }
            samples.push_back(std::move(s));
            if (t < scenario.duration_ms) {
                rt.step(1000); /* 1 ms virtual step */
            }
        }

        bool allPassed = false;
        evaluateAssertions(scenario, samples, result.outcomes, allPassed);
        result.ok = allPassed;
        result.reportJson = buildReport(scenario, allPassed, result.outcomes);
        return result;
    }

    /* Legacy path: static observation timeline from the fixture + inputs. */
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

    std::map<std::string, int64_t> current;
    for (const auto &kv : config.observations) {
        current[kv.first] = kv.second.value;
    }

    std::vector<ScenarioInput> inputs = scenario.inputs;
    std::stable_sort(inputs.begin(), inputs.end(),
                     [](const ScenarioInput &a, const ScenarioInput &b) { return a.at_ms < b.at_ms; });

    std::vector<Sample> samples;
    samples.push_back({0, current});
    for (const auto &in : inputs) {
        current[in.observation] = in.set;
        samples.push_back({in.at_ms, current});
    }

    bool allPassed = false;
    evaluateAssertions(scenario, samples, result.outcomes, allPassed);
    result.ok = allPassed;
    result.reportJson = buildReport(scenario, allPassed, result.outcomes);
    return result;
}

} // namespace irr
