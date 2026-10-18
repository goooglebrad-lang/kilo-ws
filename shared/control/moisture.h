#ifndef IRR_SHARED_CONTROL_MOISTURE_H
#define IRR_SHARED_CONTROL_MOISTURE_H

/*
 * Moisture campaign core (S13), shared C11 with explicit contexts.
 *
 * A bounded moisture dose is released only inside the watering window while the
 * sensor reads dry; after each dose the campaign waits for the post-soak delay
 * before re-evaluating, so a dose is never repeated prematurely. A rolling daily
 * reservation bounds total volume, and a stale/invalid sensor inhibits the mode
 * rather than fabricating a dry reading.
 */

#include <stdbool.h>
#include <stdint.h>

#include "shared/control/quality.h"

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
    IRR_MOISTURE_TARGET_REACHED = 2
} irr_moisture_state_t;

typedef struct {
    irr_moisture_config_t cfg;
    irr_moisture_state_t state;
    uint64_t reserved_today_ul;   /* rolling reservation */
    int32_t reserved_day_index;   /* day the reservation applies to */
    int64_t soak_started_epoch;
    int64_t last_dose_epoch;
    uint32_t doses_today;
} irr_moisture_t;

typedef struct {
    irr_telemetry_t moisture;   /* soil moisture, permille (value*10^scale) */
    int64_t now_epoch;
    int32_t day_index;          /* civil day index, for rolling reset */
    bool window_open;           /* watering window open (from scheduler) */
} irr_moisture_inputs_t;

typedef struct {
    irr_moisture_state_t state;
    bool dose_now;
    uint64_t dose_ul;
} irr_moisture_outputs_t;

void irr_moisture_init(irr_moisture_t *m, const irr_moisture_config_t *cfg);

/* Restore durable reservation/state after reboot. */
void irr_moisture_restore(irr_moisture_t *m, uint64_t reserved_today_ul,
                          int32_t day_index, irr_moisture_state_t state,
                          int64_t soak_started_epoch, uint32_t doses_today);

/* Evaluate the campaign and decide whether a dose is due now. */
void irr_moisture_update(irr_moisture_t *m, const irr_moisture_inputs_t *in,
                         irr_moisture_outputs_t *out);

/* Record a released dose; enters the post-soak wait. */
void irr_moisture_record_dose(irr_moisture_t *m, uint64_t dose_ul,
                              int64_t now_epoch);

/* Explicitly terminate the campaign (target reached / manual stop). */
void irr_moisture_reach_target(irr_moisture_t *m);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_CONTROL_MOISTURE_H */
