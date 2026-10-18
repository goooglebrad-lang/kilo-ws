#ifndef IRR_SIM_SCENARIO_CONFIG_H
#define IRR_SIM_SCENARIO_CONFIG_H

/*
 * Versioned YAML configuration schema (host-only).
 *
 * The schema describes the system topology, calibration profiles and initial
 * physical state for a scenario run. Parsing is strict: unknown fields, bad
 * references, duplicate IDs, out-of-range values and unknown units are rejected
 * rather than defaulted, so a scenario can never run against a mis-specified
 * fixture.
 */

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace irr {

enum class DeviceRole { WC, PC, VC, PSU };

struct DeviceConfig {
    std::string id;
    DeviceRole role;
    std::string serial;
    int outlets = 0; /* PC only, 1..4 */
};

struct DestinationConfig {
    std::string id;
    int plants = 0; /* >= 1 */
};

struct NetworkConfig {
    std::string id;
    std::string type; /* "pyramid" | "trunk" */
    int outlet = 0;   /* PC outlet 1..4 */
    std::vector<DestinationConfig> destinations;
};

struct Observation {
    int64_t value = 0;
    std::string unit;
};

struct Config {
    int schema = 0;
    std::string name;
    std::vector<DeviceConfig> devices;
    std::vector<NetworkConfig> networks;
    std::map<std::string, double> profiles;
    std::map<std::string, Observation> observations;
};

struct ConfigResult {
    bool ok = false;
    std::string error;
    Config config;
};

/* Parse and validate a YAML configuration document. */
ConfigResult parseConfig(const std::string &yamlText, const std::string &sourceName);

} // namespace irr

#endif
