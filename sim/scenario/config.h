#ifndef IRR_SIM_SCENARIO_CONFIG_H
#define IRR_SIM_SCENARIO_CONFIG_H

/**
 * @file config.h
 * @brief Versioned YAML configuration schema (host-only).
 *
 * @req SIM-F-002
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

/**
 * @brief Device role declared in the fixture topology.
 */
enum class DeviceRole {
    WC,  /**< watering controller */
    PC,  /**< pressure controller */
    VC,  /**< valve controller */
    PSU  /**< power supply unit */
};

/**
 * @brief A single device declared by the configuration topology.
 */
struct DeviceConfig {
    std::string id;      /**< unique device identifier */
    DeviceRole role;     /**< role in the topology */
    std::string serial;  /**< non-empty device serial */
    int outlets = 0;     /**< PC only, 1..4 */
};

/**
 * @brief A watering destination declared on a network.
 */
struct DestinationConfig {
    std::string id;    /**< unique destination identifier */
    int plants = 0;    /**< number of plants, >= 1 */
};

/**
 * @brief A network (pyramid or trunk) attached to a PC outlet.
 */
struct NetworkConfig {
    std::string id;                              /**< unique network identifier */
    std::string type;                            /**< "pyramid" | "trunk" */
    int outlet = 0;                              /**< PC outlet 1..4 */
    std::vector<DestinationConfig> destinations; /**< ordered destinations on the network */
};

/**
 * @brief An initial physical observation value and its unit.
 */
struct Observation {
    int64_t value = 0;  /**< observed integer value */
    std::string unit;   /**< unit name; must be a known unit */
};

/**
 * @brief Parsed and validated configuration fixture.
 */
struct Config {
    int schema = 0;                                    /**< schema version; must be 1 */
    std::string name;                                  /**< non-empty configuration name */
    std::vector<DeviceConfig> devices;                 /**< declared devices */
    std::vector<NetworkConfig> networks;               /**< declared networks */
    std::map<std::string, double> profiles;            /**< named numeric calibration profiles */
    std::map<std::string, Observation> observations;   /**< initial physical observations */
};

/**
 * @brief Outcome of parsing a configuration document.
 */
struct ConfigResult {
    bool ok = false;    /**< true when parsing and validation succeeded */
    std::string error;  /**< human-readable error when @ref ConfigResult::ok is false */
    Config config;      /**< parsed configuration when @ref ConfigResult::ok is true */
};

/**
 * @brief Parse and validate a YAML configuration document.
 *
 * @param yamlText    YAML document text.
 * @param sourceName  Name used to prefix error messages (usually the file path).
 * @return            Parse result; @ref ConfigResult::ok is false and
 *                    @ref ConfigResult::error is set on any schema violation.
 *
 * @note Parsing is strict: duplicate keys, unknown fields, duplicate or empty
 *       IDs, out-of-range values and unknown units are rejected rather than
 *       defaulted.
 */
ConfigResult parseConfig(const std::string &yamlText, const std::string &sourceName);

} // namespace irr

#endif
