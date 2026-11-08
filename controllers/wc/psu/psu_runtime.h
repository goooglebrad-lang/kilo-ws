#ifndef IRR_CONTROLLERS_WC_PSU_PSU_RUNTIME_H
#define IRR_CONTROLLERS_WC_PSU_PSU_RUNTIME_H

/**
 * @file psu_runtime.h
 * @brief C bridge over the C++ PsuController (S34).
 * @req WC-T-005
 * @req WC-T-006
 *
 * Lets the C `psu/main.c` task drive the real controller on a periodic beat
 * instead of only running the self-check. Values cross the bridge as plain
 * integers; the bridge applies the scaled-unit convention (scale -3).
 */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief C-level sample for one control step.
 */
typedef struct {
    int32_t rail_mv[4];         /**< Rail voltage, mV, indexed by rail. */
    int32_t rail_ma[4];         /**< Rail current, mA, indexed by rail. */
    int32_t battery_mv;         /**< Battery voltage, mV. */
    int32_t temp_mc;            /**< Temperature, mC. */
    bool mains_present;         /**< Mains supply is present. */
    bool ccu_heartbeat_ok;      /**< CCU heartbeat is currently healthy. */
    bool shutdown_requested;    /**< Request to withdraw every gated rail. */
    bool update_in_progress;    /**< Firmware update is in progress. */
    bool pc_externally_powered; /**< Standalone PC has its own supply. */
    uint64_t now_us;            /**< Monotonic step instant, microseconds. */
} irr_psu_inputs_c_t;

/**
 * @brief C-level commanded outputs for one control step.
 */
typedef struct {
    bool rail_enabled[4]; /**< Per-rail enable command, indexed by rail. */
    bool ccu_boot_enable; /**< CCU boot/hold enable. */
    int source;           /**< irr::psu::PowerSource as an integer. */
    bool fault_latched;   /**< Fault is latched; only a reset clears it. */
    int indicator;        /**< irr::psu::Indicator as an integer. */
} irr_psu_outputs_c_t;

/**
 * @brief Reset the shared runtime controller.
 *
 * @note Clears a latched fault and the CCU-loss inhibited state.
 */
void irr_psu_runtime_reset(void);

/**
 * @brief Drive the shared runtime controller with one C-level sample.
 *
 * @param in_c   C input sample; must not be NULL.
 * @param out_c  C output destination; must not be NULL.
 *
 * @note All telemetry channels are promoted to valid samples with scale -3;
 *       the C input struct has no quality or scale fields.
 * @note The controller's @c power_state_for_update output is not bridged.
 */
void irr_psu_runtime_step(const irr_psu_inputs_c_t *in, irr_psu_outputs_c_t *out);

#ifdef __cplusplus
}
#endif

#endif /* IRR_CONTROLLERS_WC_PSU_PSU_RUNTIME_H */
