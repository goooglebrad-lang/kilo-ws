#include "sim/scenario/scenario.h"

#include <set>
#include <sstream>
#include <yaml-cpp/yaml.h>

#include "sim/scenario/yaml_util.h"

namespace irr {

bool parseCmpOp(const std::string &s, CmpOp &op)
{
    if (s == "lt") {
        op = CmpOp::LT;
    } else if (s == "le") {
        op = CmpOp::LE;
    } else if (s == "eq") {
        op = CmpOp::EQ;
    } else if (s == "ge") {
        op = CmpOp::GE;
    } else if (s == "gt") {
        op = CmpOp::GT;
    } else {
        return false;
    }
    return true;
}

bool applyCmpOp(CmpOp op, int64_t a, int64_t b)
{
    switch (op) {
    case CmpOp::LT: return a < b;
    case CmpOp::LE: return a <= b;
    case CmpOp::EQ: return a == b;
    case CmpOp::GE: return a >= b;
    case CmpOp::GT: return a > b;
    }
    return false;
}

namespace {

bool checkKeys(const YAML::Node &map, const std::set<std::string> &allowed,
               const std::string &where, std::string &error)
{
    for (const auto &kv : map) {
        std::string key = kv.first.as<std::string>();
        if (allowed.count(key) == 0) {
            std::ostringstream os;
            os << where << ": unknown field '" << key << "'";
            error = os.str();
            return false;
        }
    }
    return true;
}

bool parseAssertionKind(const std::string &s, AssertionKind &kind)
{
    if (s == "always") {
        kind = AssertionKind::ALWAYS;
    } else if (s == "never") {
        kind = AssertionKind::NEVER;
    } else if (s == "eventually_within") {
        kind = AssertionKind::EVENTUALLY_WITHIN;
    } else {
        return false;
    }
    return true;
}

} // namespace

ScenarioResult parseScenario(const std::string &yamlText, const std::string &sourceName)
{
    ScenarioResult result;
    std::string &err = result.error;
    Scenario &sc = result.scenario;

    std::string dup;
    if (findDuplicateKey(yamlText, dup)) {
        err = sourceName + ": duplicate key '" + dup + "'";
        return result;
    }

    YAML::Node root;
    try {
        root = YAML::Load(yamlText);
    } catch (const YAML::Exception &e) {
        err = sourceName + ": YAML parse error: " + e.what();
        return result;
    }

    if (!root.IsMap()) {
        err = sourceName + ": scenario must be a mapping";
        return result;
    }

    if (!checkKeys(root, {"schema", "id", "config", "seed", "duration_ms",
                          "inputs", "assertions"},
                   sourceName, err)) {
        return result;
    }

    if (!root["schema"] || !root["schema"].IsScalar()) {
        err = sourceName + ": missing 'schema'";
        return result;
    }
    sc.schema = root["schema"].as<int>();
    if (sc.schema != 1) {
        err = sourceName + ": unsupported schema version " + std::to_string(sc.schema);
        return result;
    }

    if (!root["id"] || !root["id"].IsScalar()) {
        err = sourceName + ": missing 'id'";
        return result;
    }
    sc.id = root["id"].as<std::string>();
    if (sc.id.empty()) {
        err = sourceName + ": 'id' must be non-empty";
        return result;
    }

    if (!root["config"] || !root["config"].IsScalar()) {
        err = sourceName + ": missing 'config' (fixture name)";
        return result;
    }
    sc.config = root["config"].as<std::string>();

    if (root["seed"]) {
        sc.seed = root["seed"].as<uint64_t>();
    }

    if (!root["duration_ms"] || !root["duration_ms"].IsScalar()) {
        err = sourceName + ": missing 'duration_ms'";
        return result;
    }
    sc.duration_ms = root["duration_ms"].as<int64_t>();
    if (sc.duration_ms <= 0) {
        err = sourceName + ": 'duration_ms' must be > 0";
        return result;
    }

    if (root["inputs"] && root["inputs"].IsSequence()) {
        for (const auto &in : root["inputs"]) {
            if (!checkKeys(in, {"at_ms", "observation", "set"},
                           sourceName + ".inputs", err)) {
                return result;
            }
            ScenarioInput si;
            if (!in["at_ms"] || !in["at_ms"].IsScalar()) {
                err = sourceName + ": input missing 'at_ms'";
                return result;
            }
            si.at_ms = in["at_ms"].as<int64_t>();
            if (si.at_ms < 0 || si.at_ms > sc.duration_ms) {
                err = sourceName + ": input 'at_ms' outside [0, duration_ms]";
                return result;
            }
            if (!in["observation"] || !in["observation"].IsScalar()) {
                err = sourceName + ": input missing 'observation'";
                return result;
            }
            si.observation = in["observation"].as<std::string>();
            if (!in["set"] || !in["set"].IsScalar()) {
                err = sourceName + ": input missing 'set'";
                return result;
            }
            si.set = in["set"].as<int64_t>();
            sc.inputs.push_back(si);
        }
    }

    if (root["assertions"] && root["assertions"].IsSequence()) {
        for (const auto &a : root["assertions"]) {
            if (!checkKeys(a, {"kind", "observation", "op", "value", "within_ms"},
                           sourceName + ".assertions", err)) {
                return result;
            }
            Assertion as;
            if (!a["kind"] || !a["kind"].IsScalar() ||
                !parseAssertionKind(a["kind"].as<std::string>(), as.kind)) {
                err = sourceName + ": assertion missing/unknown 'kind'";
                return result;
            }
            if (!a["observation"] || !a["observation"].IsScalar()) {
                err = sourceName + ": assertion missing 'observation'";
                return result;
            }
            as.observation = a["observation"].as<std::string>();
            if (!a["op"] || !a["op"].IsScalar() ||
                !parseCmpOp(a["op"].as<std::string>(), as.op)) {
                err = sourceName + ": assertion missing/unknown 'op'";
                return result;
            }
            if (!a["value"] || !a["value"].IsScalar()) {
                err = sourceName + ": assertion missing 'value'";
                return result;
            }
            as.value = a["value"].as<int64_t>();
            if (as.kind == AssertionKind::EVENTUALLY_WITHIN) {
                if (!a["within_ms"] || !a["within_ms"].IsScalar()) {
                    err = sourceName + ": eventually_within missing 'within_ms'";
                    return result;
                }
                as.within_ms = a["within_ms"].as<int64_t>();
                if (as.within_ms <= 0) {
                    err = sourceName + ": 'within_ms' must be > 0";
                    return result;
                }
            }
            sc.assertions.push_back(as);
        }
    }

    result.ok = true;
    return result;
}

} // namespace irr
