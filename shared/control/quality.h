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
 * Measurement provenance (source) and validity are two independent dimensions
 * (GR: "a calibrated estimate can be valid without becoming a measurement").
 * A SIMULATED value must never appear in a production view.
 */
typedef enum {
    IRR_MEAS_SOURCE_MEASURED = 0,
    IRR_MEAS_SOURCE_ESTIMATED = 1,
    IRR_MEAS_SOURCE_CONFIGURED = 2,
    IRR_MEAS_SOURCE_SIMULATED = 3
} irr_measurement_source_t;

typedef enum {
    IRR_VALIDITY_VALID = 0,
    IRR_VALIDITY_STALE = 1,
    IRR_VALIDITY_INVALID = 2,
    IRR_VALIDITY_UNSUPPORTED = 3,
    IRR_VALIDITY_UNKNOWN = 4
} irr_validity_t;

/*
 * A typed measurement: device/sensor/series identity, scaled value/unit,
 * calibration revision, provenance/validity, sample age, boot context and
 * uncertainty. Remote monotonic timestamps are never interpreted as WC uptime.
 */
typedef struct {
    uint32_t device_id;        /* immutable device serial */
    uint16_t sensor_id;        /* physical sensor/channel */
    uint16_t series_id;        /* measurement series (history key) */
    int64_t value;             /* scaled value = value * 10^scale */
    int32_t scale;
    uint16_t unit;             /* unit code (see irr_unit_t) */
    uint32_t calibration_revision;
    irr_measurement_source_t source;
    irr_validity_t validity;
    int64_t sample_age_us;     /* age at observation (monotonic) */
    uint32_t boot_id;          /* node boot/session context */
    uint64_t uncertainty;      /* scaled absolute uncertainty, 0 = none */
} irr_measurement_t;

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
