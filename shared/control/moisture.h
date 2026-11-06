#ifndef IRR_SHARED_CONTROL_MOISTURE_H
#define IRR_SHARED_CONTROL_MOISTURE_H

/*
 * Moisture campaign core (S13), shared C11 with explicit contexts.
 *
 * A bounded moisture dose is released only inside the watering window while the
 * sensor reads dry; after each dose the campaign waits for the post-soak delay
 * before re-evaluating. Soak and rolling-cap aging use only local monotonic
 * microseconds, never civil time. A compact conservative bucket retains every
 * charge until 24h after the most recent dose (possibly longer than exact
 * rolling debits, never shorter). This policy state is not the shared tank
 * ledger or a durable admission transaction. Producers still own freshness
 * qualification; calibrated sensor bindings/age limits remain required.
 */

#include <stdbool.h>
#include <stdint.h>

#include "shared/control/quality.h"
#include "shared/control/time.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint64_t dose_ul;               /* per-dose volume, microlitres */
    uint64_t daily_cap_ul;          /* rolling daily cap, microlitres */
    int32_t dry_threshold_permille; /* below this = dry */
    int32_t wet_threshold_permille; /* at/above this = target reached */
    uint32_t soak_minutes;          /* post-soak validation delay */
} irr_moisture_config_t;

typedef enum {
    IRR_MOISTURE_IDLE = 0,
    IRR_MOISTURE_AWAITING_SOAK = 1,
    IRR_MOISTURE_TARGET_REACHED = 2,
    IRR_MOISTURE_INHIBITED = 3
} irr_moisture_state_t;

typedef struct {
    irr_moisture_config_t cfg;
    irr_moisture_state_t state;
    uint64_t reserved_ul;
    irr_time_us soak_started_us;
    irr_time_us last_dose_us;
    irr_time_us last_now_us;
    uint32_t doses_reserved;
} irr_moisture_t;

typedef struct {
    irr_telemetry_t moisture;   /* soil moisture, permille (value*10^scale) */
    irr_time_us now_us;
    bool window_open;           /* watering window open (from scheduler) */
} irr_moisture_inputs_t;

typedef struct {
    irr_moisture_state_t state;
    bool dose_now;
    uint64_t dose_ul;
} irr_moisture_outputs_t;

void irr_moisture_init(irr_moisture_t *m, const irr_moisture_config_t *cfg);
bool irr_moisture_config_valid(const irr_moisture_config_t *cfg);

/* Restore validated aggregate evidence after reboot. Unknown downtime does not
 * age reservations or soak: both rebase conservatively to this boot instant.
 * Legacy civil-day/epoch inputs must not be converted into elapsed time.
 * Invalid evidence inhibits the context. Encoding/storage is an owner duty. */
bool irr_moisture_restore(irr_moisture_t *m, uint64_t reserved_ul,
                          irr_moisture_state_t state, uint32_t doses_reserved,
                          irr_time_us now_us);

/* Evaluate the campaign and decide whether a dose is due now. */
void irr_moisture_update(irr_moisture_t *m, const irr_moisture_inputs_t *in,
                         irr_moisture_outputs_t *out);

/* Record a released dose; enters the post-soak wait. */
bool irr_moisture_record_dose(irr_moisture_t *m, uint64_t dose_ul,
                              irr_time_us now_us);
/* While admitted work is queued/active, defer soak and bucket aging. The owner
 * must continue holding until a correlated terminal result; loss/cancellation
 * without such evidence remains conservative, not automatic permission. */
bool irr_moisture_hold(irr_moisture_t *m, irr_time_us now_us);

/* Explicitly terminate the campaign (target reached / manual stop). */
void irr_moisture_reach_target(irr_moisture_t *m);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_CONTROL_MOISTURE_H */
