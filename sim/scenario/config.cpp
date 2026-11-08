/**
 * @file config.cpp
 * @brief Implementation of the strict YAML configuration parser (see config.h).
 * @req SIM-F-002
 */

#include "sim/scenario/config.h"

#include <cmath>
#include <set>
#include <sstream>
#include <yaml-cpp/yaml.h>

#include "sim/scenario/yaml_util.h"

namespace irr {

namespace {

/**
 * @brief Test whether @p u is one of the accepted observation units.
 */
bool isKnownUnit(const std::string &u)
{
    static const std::set<std::string> units = {
        "ml", "l", "ul", "mV", "mA", "Pa", "kPa", "permille",
        "percent", "celsius", "lux", "hz", "count", "s"
    };
    return units.count(u) != 0;
}

/**
 * @brief Reject unknown fields in a YAML mapping.
 */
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

/**
 * @brief Parse a device-role name.
 */
bool parseDeviceRole(const std::string &s, DeviceRole &role, std::string &error)
{
    if (s == "wc") {
        role = DeviceRole::WC;
    } else if (s == "pc") {
        role = DeviceRole::PC;
    } else if (s == "vc") {
        role = DeviceRole::VC;
    } else if (s == "psu") {
        role = DeviceRole::PSU;
    } else {
        error = "unknown device role '" + s + "'";
        return false;
    }
    return true;
}

} // namespace

/**
 * @brief Parse and validate a YAML configuration document.
 *
 *                    @ref ConfigResult::error is set on any schema violation.
 *
 * @note Parsing is strict: duplicate keys, unknown fields, duplicate or empty
 *       IDs, out-of-range values and unknown units are rejected.
 */
ConfigResult parseConfig(const std::string &yamlText, const std::string &sourceName)
{
    ConfigResult result;
    std::string &err = result.error;
    Config &cfg = result.config;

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
        err = sourceName + ": config must be a mapping";
        return result;
    }

    if (!checkKeys(root, {"schema", "name", "topology", "profiles", "physical"},
                   sourceName, err)) {
        return result;
    }

    if (!root["schema"] || !root["schema"].IsScalar()) {
        err = sourceName + ": missing 'schema'";
        return result;
    }
    cfg.schema = root["schema"].as<int>();
    if (cfg.schema != 1) {
        err = sourceName + ": unsupported schema version " + std::to_string(cfg.schema);
        return result;
    }

    if (!root["name"] || !root["name"].IsScalar()) {
        err = sourceName + ": missing 'name'";
        return result;
    }
    cfg.name = root["name"].as<std::string>();
    if (cfg.name.empty()) {
        err = sourceName + ": 'name' must be non-empty";
        return result;
    }

    /* topology */
    const YAML::Node topo = root["topology"];
    if (!topo || !topo.IsMap()) {
        err = sourceName + ": missing 'topology'";
        return result;
    }
    if (!checkKeys(topo, {"devices", "networks"}, sourceName + ".topology", err)) {
        return result;
    }

    std::set<std::string> deviceIds;
    std::set<std::string> networkIds;
    bool hasPc = false;

    const YAML::Node devices = topo["devices"];
    if (devices && devices.IsSequence()) {
        for (const auto &d : devices) {
            if (!checkKeys(d, {"id", "role", "serial", "outlets"},
                           sourceName + ".topology.devices", err)) {
                return result;
            }
            if (!d["id"] || !d["id"].IsScalar()) {
                err = sourceName + ": device missing 'id'";
                return result;
            }
            DeviceConfig dev;
            dev.id = d["id"].as<std::string>();
            if (dev.id.empty() || !deviceIds.insert(dev.id).second) {
                err = sourceName + ": duplicate or empty device id '" + dev.id + "'";
                return result;
            }
            if (!d["role"] || !parseDeviceRole(d["role"].as<std::string>(), dev.role, err)) {
                err = sourceName + ": device '" + dev.id + "' " + err;
                return result;
            }
            if (!d["serial"] || !d["serial"].IsScalar()) {
                err = sourceName + ": device '" + dev.id + "' missing 'serial'";
                return result;
            }
            dev.serial = d["serial"].as<std::string>();
            if (dev.serial.empty()) {
                err = sourceName + ": device '" + dev.id + "' empty serial";
                return result;
            }
            if (d["outlets"]) {
                dev.outlets = d["outlets"].as<int>();
            }
            if (dev.role == DeviceRole::PC) {
                hasPc = true;
                if (dev.outlets < 1 || dev.outlets > 4) {
                    err = sourceName + ": PC '" + dev.id + "' outlets must be 1..4";
                    return result;
                }
            }
            cfg.devices.push_back(dev);
        }
    }

    const YAML::Node networks = topo["networks"];
    if (networks && networks.IsSequence()) {
        for (const auto &n : networks) {
            if (!checkKeys(n, {"id", "type", "outlet", "destinations"},
                           sourceName + ".topology.networks", err)) {
                return result;
            }
            if (!n["id"] || !n["id"].IsScalar()) {
                err = sourceName + ": network missing 'id'";
                return result;
            }
            NetworkConfig net;
            net.id = n["id"].as<std::string>();
            if (net.id.empty() || !networkIds.insert(net.id).second) {
                err = sourceName + ": duplicate or empty network id '" + net.id + "'";
                return result;
            }
            if (!n["type"] || !n["type"].IsScalar()) {
                err = sourceName + ": network '" + net.id + "' missing 'type'";
                return result;
            }
            net.type = n["type"].as<std::string>();
            if (net.type != "pyramid" && net.type != "trunk") {
                err = sourceName + ": network '" + net.id + "' unknown type '" + net.type + "'";
                return result;
            }
            if (!n["outlet"] || !n["outlet"].IsScalar()) {
                err = sourceName + ": network '" + net.id + "' missing 'outlet'";
                return result;
            }
            net.outlet = n["outlet"].as<int>();
            if (net.outlet < 1 || net.outlet > 4) {
                err = sourceName + ": network '" + net.id + "' outlet must be 1..4";
                return result;
            }

            std::set<std::string> dstIds;
            const YAML::Node dsts = n["destinations"];
            if (dsts && dsts.IsSequence()) {
                for (const auto &dst : dsts) {
                    if (!checkKeys(dst, {"id", "plants"},
                                   sourceName + ".topology.networks.destinations", err)) {
                        return result;
                    }
                    DestinationConfig d;
                    if (!dst["id"] || !dst["id"].IsScalar()) {
                        err = sourceName + ": destination missing 'id'";
                        return result;
                    }
                    d.id = dst["id"].as<std::string>();
                    if (d.id.empty() || !dstIds.insert(d.id).second) {
                        err = sourceName + ": duplicate or empty destination id '" + d.id + "'";
                        return result;
                    }
                    if (!dst["plants"] || !dst["plants"].IsScalar()) {
                        err = sourceName + ": destination '" + d.id + "' missing 'plants'";
                        return result;
                    }
                    d.plants = dst["plants"].as<int>();
                    if (d.plants < 1) {
                        err = sourceName + ": destination '" + d.id + "' plants must be >= 1";
                        return result;
                    }
                    net.destinations.push_back(d);
                }
            }
            cfg.networks.push_back(net);
        }
    }

    /* A network outlet references a PC; require a PC device when networks exist. */
    if (!cfg.networks.empty() && !hasPc) {
        err = sourceName + ": networks present but no PC device declared";
        return result;
    }

    /* profiles */
    if (root["profiles"]) {
        const YAML::Node profs = root["profiles"];
        if (!profs.IsMap()) {
            err = sourceName + ": 'profiles' must be a mapping";
            return result;
        }
        for (const auto &kv : profs) {
            double v = kv.second.as<double>();
            if (!std::isfinite(v)) {
                err = sourceName + ": profile '" + kv.first.as<std::string>() + "' not a finite number";
                return result;
            }
            cfg.profiles[kv.first.as<std::string>()] = v;
        }
    }

    /* physical observations */
    if (root["physical"]) {
        const YAML::Node phys = root["physical"];
        if (!phys.IsMap() ||
            !checkKeys(phys, {"observations"}, sourceName + ".physical", err)) {
            if (err.empty()) {
                err = sourceName + ": 'physical' must be a mapping";
            }
            return result;
        }
        if (phys["observations"]) {
            const YAML::Node obs = phys["observations"];
            if (!obs.IsMap()) {
                err = sourceName + ": 'physical.observations' must be a mapping";
                return result;
            }
            for (const auto &kv : obs) {
                const std::string name = kv.first.as<std::string>();
                if (cfg.observations.count(name) != 0) {
                    err = sourceName + ": duplicate observation '" + name + "'";
                    return result;
                }
                const YAML::Node o = kv.second;
                if (!o.IsMap() ||
                    !checkKeys(o, {"value", "unit"}, sourceName + ".physical.observations", err)) {
                    if (err.empty()) {
                        err = sourceName + ": observation '" + name + "' must be a mapping";
                    }
                    return result;
                }
                Observation ov;
                if (!o["value"] || !o["value"].IsScalar()) {
                    err = sourceName + ": observation '" + name + "' missing 'value'";
                    return result;
                }
                ov.value = o["value"].as<int64_t>();
                if (!o["unit"] || !o["unit"].IsScalar()) {
                    err = sourceName + ": observation '" + name + "' missing 'unit'";
                    return result;
                }
                ov.unit = o["unit"].as<std::string>();
                if (!isKnownUnit(ov.unit)) {
                    err = sourceName + ": observation '" + name + "' unknown unit '" + ov.unit + "'";
                    return result;
                }
                cfg.observations[name] = ov;
            }
        }
    }

    result.ok = true;
    return result;
}

} // namespace irr
