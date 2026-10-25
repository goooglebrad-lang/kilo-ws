#ifndef IRR_CONTROLLERS_WC_PSU_PSU_RUNTIME_H
#define IRR_CONTROLLERS_WC_PSU_PSU_RUNTIME_H

/*
 * C bridge over the C++ PsuController (S34): lets the C `psu/main.c` task drive
 * the real controller on a periodic beat instead of only running the self-check.
 */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int32_t rail_mv[4];      /* rail voltage, mV */
    int32_t rail_ma[4];      /* rail current, mA */
    int32_t battery_mv;      /* battery voltage, mV */
    int32_t temp_mc;         /* temperature, mC */
    bool mains_present;
    bool ccu_heartbeat_ok;
    bool shutdown_requested;
    bool update_in_progress;
    bool pc_externally_powered;
    uint64_t now_us;
} irr_psu_inputs_c_t;

typedef struct {
    bool rail_enabled[4];
    bool ccu_boot_enable;
    int source;        /* irr::psu::PowerSource */
    bool fault_latched;
    int indicator;     /* irr::psu::Indicator */
} irr_psu_outputs_c_t;

void irr_psu_runtime_reset(void);
void irr_psu_runtime_step(const irr_psu_inputs_c_t *in, irr_psu_outputs_c_t *out);

#ifdef __cplusplus
}
#endif

#endif /* IRR_CONTROLLERS_WC_PSU_PSU_RUNTIME_H */
