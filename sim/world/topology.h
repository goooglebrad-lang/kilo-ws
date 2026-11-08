#ifndef IRR_SIM_WORLD_TOPOLOGY_H
#define IRR_SIM_WORLD_TOPOLOGY_H

/**
 * @file topology.h
 * @brief Host-only configurable device topology for the simulator Web UI.
 *
 * @req SIM-T-008
 *
 * A single mandatory WC, a bounded list of PCs (seeded with one), each with a
 * fixed set of four irrigation lines, each line holding 0..30 VCs. This is a
 * separate in-memory model from the mass-balance HydraulicSystem and the scoped
 * FaultInjector (which remain untouched for the legacy scenario/physics routes).
 *
 * Per-object faults are plain booleans here (not scope/id pairs): the simulator
 * UI toggles them directly and the pressure-propagation pass consumes them.
 */

#include <cstdint>
#include <vector>

namespace irr {

/** @brief Maximum number of PCs (future-proof; seeded with 1). */
constexpr int kMaxPc = 4;
/** @brief Fixed number of irrigation lines per PC. */
constexpr int kLinesPerPc = 4;
/** @brief Maximum number of VCs per line. */
constexpr int kMaxVcPerLine = 30;

/**
 * @brief Configurable WC (master) state.
 */
struct WcState {
    char serial[16];             /**< WC serial string. */
    bool irrigation_active;      /**< (a) current irrigation status. */
    int year, month, day;        /**< (b) date/time settings. */
    int hour, minute, second;    /**< (b) date/time settings. */
    int schedule_start_min;      /**< (c) schedule start, minutes since midnight. */
    int schedule_duration_min;   /**< (c) schedule duration in minutes. */
    int64_t tank_water_ml;       /**< (d) water meter reading in milliliters. */
    int64_t tank_capacity_ml;    /**< (d) tank capacity in milliliters. */
    bool fault_rs485;            /**< (e) RS-485 peripheral failure. */
    bool fault_config_flash;     /**< (e) config-flash failure. */
    bool fault_oled;             /**< (e) OLED failure. */
    bool fault_buzzer;           /**< (e) buzzer failure. */
};

/**
 * @brief Configurable VC (valve controller) state.
 */
struct VcState {
    int id;                      /**< 1..30 within its line. */
    char serial[16];             /**< VC serial string. */
    int address;                 /**< RS-485 network address (editable). */
    int64_t light_lux;           /**< (a) light sensor reading in lux. */
    int64_t temp_mc;             /**< (a) temperature in milli-degrees C. */
    int64_t moisture_pct;        /**< (a) soil moisture in percent (0..100). */
    int64_t pressure_pa;         /**< (d) measured pressure (derived, read-only). */
    bool pressure_valid;         /**< Whether @ref pressure_pa is valid. */
    bool fault_valve;            /**< (b) valve failure. */
    bool fault_pressure_sensor;  /**< (c) pressure sensor failure. */
    bool fault_temp_sensor;      /**< Temperature sensor failure. */
    bool fault_light_sensor;     /**< Light sensor failure. */
    bool fault_moisture_sensor;  /**< (D11/D27) soil-moisture sensor failure. */
};

/**
 * @brief Physical network type (system.md section 4, config fixtures).
 *
 * A single feed line, a trunk with branches, or a pyramid. Values match the WC
 * API constants.
 */
enum class NetworkType : uint8_t {
    kLine = 0,    /**< Single feed line. */
    kTrunk = 1,   /**< Trunk with branches. */
    kPyramid = 2  /**< Pyramid network. */
};

/**
 * @brief One irrigation line under a PC.
 */
struct LineState {
    int id;                      /**< 1..4. */
    NetworkType network_type = NetworkType::kPyramid; /**< Physical network type. */
    bool valve_open;             /**< Line valve position. */
    bool fault_break;            /**< Hydraulic line break. */
    std::vector<VcState> vcs;    /**< VCs on the line (0..30). */
};

/**
 * @brief Configurable PC (pump controller) state.
 */
struct PcState {
    int id;                      /**< 1..kMaxPc. */
    char serial[16];             /**< PC serial string. */
    int address;                 /**< RS-485 network address (editable). */
    bool pump_on;                /**< Pump command/state. */
    int64_t pressure_setpoint_pa; /**< Pump output pressure setpoint, pascals. */
    bool fault_leak;             /**< Leak simulation. */
    bool fault_config_storage;   /**< Config-storage failure. */
    bool fault_pump;             /**< Pump failure. */
    bool fault_valve;            /**< PC-side valve failure. */
    bool fault_water_meter;      /**< Water-meter failure. */
    bool fault_rs485;            /**< RS-485 failure. */
    bool fault_flow;             /**< (D11/D24) no-flow hydraulic fault. */
    uint8_t active_pump;         /**< (D25) 0 auto, 1 main, 2 reserve. */
    /* PC LEVEL sensor (pc.md:15): tank level reported over RS-485. Valid=false
     * keeps the WC stub/tank model as the fallback (no fabricated data). */
    int64_t level_ml = 0;        /**< Reported tank level in milliliters. */
    bool level_valid = false;    /**< Whether @ref level_ml is valid. */
    std::vector<LineState> lines; /**< Lines under the PC (always 4). */
};

/**
 * @brief Complete simulated device topology.
 */
struct SimTopology {
    WcState wc;                  /**< The single WC. */
    std::vector<PcState> pcs;    /**< PCs (bounded by @ref kMaxPc). */
    bool physical_sim_enabled;   /**< Master toggle for the hydraulic environment. */
};

/**
 * @brief Build the seeded topology.
 * @return WC + 1 PC + 4 lines (2/1/1/0 VCs) with physical sim enabled.
 */
SimTopology makeDefaultTopology();

/**
 * @brief Find a line by PC id and line id.
 * @param topo    Topology to search.
 * @param pcId    PC id.
 * @param lineId  Line id.
 * @return        Pointer to the line, or null when not found.
 */
LineState *findLine(SimTopology &topo, int pcId, int lineId);
/**
 * @brief Find a VC by PC id, line id and VC id.
 * @param topo    Topology to search.
 * @param pcId    PC id.
 * @param lineId  Line id.
 * @param vcId    VC id (1-based within the line).
 * @return        Pointer to the VC, or null when not found.
 */
VcState *findVc(SimTopology &topo, int pcId, int lineId, int vcId);

/**
 * @brief Append a VC with the next contiguous id and a globally unique serial.
 * @param topo  Topology supplying the serial suffix.
 * @param line  Line to append to.
 * @return      Pointer to the appended VC, or null when the line is full.
 *
 * @note The serial is formatted as VC-%04d and a free RS-485 address is
 *       assigned; the remaining readings use the same seed values as
 *       makeDefaultTopology().
 */
VcState *addVc(SimTopology &topo, LineState &line);

/**
 * @brief Remove a VC by 1-based id and renumber the remainder.
 * @param line   Line to modify.
 * @param vcId   1-based VC id to remove.
 * @return       true when removed, false for an out-of-range id.
 */
bool removeVc(LineState &line, int vcId);

/**
 * @brief Next unique VC serial suffix.
 * @param topo  Topology to scan.
 * @return      Maximum existing VC-%04d numeric suffix plus one, minimum 1.
 *
 * @note Removals leave gaps and serials are never reused.
 */
int nextVcSerial(const SimTopology &topo);

/**
 * @brief Next free RS-485 address.
 * @param topo  Topology to scan.
 * @return      max(2, highest assigned PC/VC address) + 1.
 */
int nextNodeAddress(const SimTopology &topo);

} /* namespace irr */

#endif /* IRR_SIM_WORLD_TOPOLOGY_H */
