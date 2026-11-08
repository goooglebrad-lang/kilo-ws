#ifndef IRR_CONTROLLERS_WC_PSU_PSU_CONTROLLER_H
#define IRR_CONTROLLERS_WC_PSU_PSU_CONTROLLER_H

/**
 * @file psu_controller.h
 * @brief PSU (power supply unit) coordination controller.
 * @req WC-T-005
 * @req WC-T-006
 *
 * Static-state C++ controller (no heap, no exceptions, no RTTI, no static
 * local objects) so it links onto the STM32G030K6 without a C++ runtime. It
 * consumes the shared C telemetry primitive (irr_telemetry_t) and never talks
 * to a network; protections are entirely local and do not depend on a working
 * HTTP server.
 */

#include <cstdint>

#include "shared/control/quality.h"

namespace irr {
namespace psu {

/**
 * @brief Gated rail identifiers.
 *
 * The enumerator values are also indices into the fixed-size rail arrays in
 * @ref PsuInputs and @ref PsuOutputs.
 */
enum class RailId : uint8_t {
    Rail12V = 0, /**< PC/VC common rail (also the standalone-PC external rail). */
    Rail5V = 1,  /**< 5 V rail. */
    Rail3V3 = 2, /**< 3.3 V rail. */
    Ccu = 3,     /**< CCU supply rail. */
    Count = 4    /**< Number of rails; not a usable rail index. */
};

/** @brief Number of rails tracked by @ref PsuInputs and @ref PsuOutputs. */
constexpr int kRailCount = 4;

/**
 * @brief Power source selected for the current step.
 */
enum class PowerSource : uint8_t {
    Off = 0,    /**< No usable source (mains absent and battery unusable). */
    Mains = 1,  /**< Mains supply is present. */
    Battery = 2 /**< Mains absent and valid battery telemetry is above minimum. */
};

/**
 * @brief Indicator pattern requested for the current step.
 */
enum class Indicator : uint8_t {
    Off = 0,         /**< Dark. */
    SupplyCheck = 1, /**< Slow blink during bring-up supply checks. */
    Running = 2,     /**< Solid. */
    CcuLost = 3,     /**< Fast blink while the CCU heartbeat is missing. */
    Fault = 4,       /**< Rapid blink, latched. */
    Update = 5       /**< Update in progress. */
};

/**
 * @brief Sampled inputs for one control step.
 *
 * Scaled values follow @ref irr_telemetry_t (physical = value * 10^scale). A
 * channel whose quality is not @ref IRR_QUALITY_VALID is treated as
 * unavailable, never as a zero reading.
 */
struct PsuInputs {
    irr_telemetry_t rail_mv[kRailCount]; /**< Rail voltage, scaled mV. */
    irr_telemetry_t rail_ma[kRailCount]; /**< Rail current, scaled mA. */
    irr_telemetry_t battery_mv;          /**< Battery voltage, scaled mV. */
    irr_telemetry_t temp_mc;             /**< Temperature, scaled mC. */

    bool mains_present;         /**< Mains supply is present. */
    bool ccu_heartbeat_ok;      /**< CCU heartbeat is currently healthy. */
    bool shutdown_requested;    /**< Request to withdraw every gated rail. */
    bool update_in_progress;    /**< Firmware update is in progress. */
    bool pc_externally_powered; /**< Standalone PC has its own supply. */

    int64_t now_us; /**< Monotonic instant of this step, microseconds. */
};

/**
 * @brief Commanded outputs for one control step.
 *
 * The caller applies these to the rail drivers; the controller only computes
 * them.
 */
struct PsuOutputs {
    bool rail_enabled[kRailCount]; /**< Per-rail enable command. */
    bool ccu_boot_enable;          /**< CCU boot/hold enable. */
    PowerSource source;            /**< Selected power source. */
    bool fault_latched;            /**< Fault is latched; only reset() clears it. */
    Indicator indicator;           /**< Indicator pattern to display. */
    bool power_state_for_update;   /**< Rails preserved across an update. */
};

/**
 * @brief Two-step power bring-up and local protection state machine.
 *
 * Bring-up is Off -> RailsUp -> On: the first step requests a supply check and
 * raises the gated rails, the following step verifies rail feedback before
 * enabling the CCU boot. Local protections (rail feedback windows,
 * overcurrent, critical temperature, CCU-loss grace) are evaluated every step
 * and never depend on a network or HTTP server.
 *
 * State lives in a single file-scope object (see psu_controller.cpp), so every
 * @ref PsuController instance shares the same controller state.
 */
class PsuController {
public:
    /**
     * @brief Return the controller to its power-on state.
     *
     * Clears the latched fault, selects @ref PowerSource::Off and leaves every
     * gated rail withdrawn. This is the only way to clear a latched fault and
     * to leave the CCU-loss inhibited state.
     */
    void reset();

    /**
     * @brief Advance the controller by one control step.
     *
     * @param in   Sampled inputs for this step.
     * @param out  Commanded outputs; every field is overwritten on each call.
     *
     * @note A latched fault is sticky: once set it suppresses all rail and CCU
     *       enables on later steps and only @ref reset() clears it.
     * @note Missing or invalid rail feedback while rails are powered is a
     *       fail-safe fault, never a reason to keep powering blindly.
     */
    void step(const PsuInputs &in, PsuOutputs &out);

    /** @brief Per-rail minimum acceptable voltage, scaled mV. */
    static const int32_t kRailMinMv[kRailCount];
    /** @brief Per-rail maximum acceptable voltage, scaled mV. */
    static const int32_t kRailMaxMv[kRailCount];
    /** @brief Per-rail maximum acceptable current, scaled mA. */
    static const int32_t kRailMaxMa[kRailCount];
    /** @brief Minimum battery voltage for battery operation, scaled mV. */
    static const int32_t kBatteryMinMv;
    /** @brief Temperature at or above which a critical-temperature fault latches, scaled mC. */
    static const int32_t kTempCriticalMc;
    /** @brief CCU-loss grace period before gated rails are withdrawn, microseconds. */
    static const int64_t kCcuLossGraceUs;
};

} /* namespace psu */
} /* namespace irr */

#endif /* IRR_CONTROLLERS_WC_PSU_PSU_CONTROLLER_H */
