#ifndef IRR_SHARED_CONTROL_QUALITY_H
#define IRR_SHARED_CONTROL_QUALITY_H

/*
 * Sensor/telemetry quality contract.
 *
 * A raw reading is never trusted implicitly: every telemetry value carries a
 * quality flag, a unit-scale pair and the monotonic time it was captured, so
 * the controller can distinguish fresh valid data from stale, invalid or
 * unsupported channels. Quality is part of the shared C core and must not be
 * derived from simulator ground truth.
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    IRR_QUALITY_INVALID = 0,   /* failed conversion / open / short */
    IRR_QUALITY_STALE = 1,     /* no fresh sample within the validity window */
    IRR_QUALITY_VALID = 2,     /* usable measurement */
    IRR_QUALITY_UNSUPPORTED = 3 /* channel absent on this hardware */
} irr_quality_t;

/*
 * A scaled telemetry value. physical = value * 10^scale in the documented unit
 * (e.g. mV, mA, Pa, microlitres, permille). Timestamp is the monotonic capture
 * instant; a value whose timestamp is older than the channel validity window is
 * reported STALE, never silently re-used.
 */
typedef struct {
    int32_t value;
    int32_t scale;
    irr_quality_t quality;
    int64_t timestamp_us;
} irr_telemetry_t;

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_CONTROL_QUALITY_H */
