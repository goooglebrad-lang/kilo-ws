#ifndef IRR_SHARED_CONTROL_QUALITY_H
#define IRR_SHARED_CONTROL_QUALITY_H

/**
 * @file quality.h
 * @brief Sensor/telemetry quality contract.
 *
 * @req SYS-T-011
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

/** @brief Quality of a single sampled channel. */
typedef enum {
    IRR_QUALITY_INVALID = 0,     /**< Failed conversion / open / short. */
    IRR_QUALITY_STALE = 1,       /**< No fresh sample within the validity window. */
    IRR_QUALITY_VALID = 2,       /**< Usable measurement. */
    IRR_QUALITY_UNSUPPORTED = 3   /**< Channel absent on this hardware. */
} irr_quality_t;

/**
 * @brief Measurement provenance (source).
 *
 * Provenance and validity are two independent dimensions (a calibrated
 * estimate can be valid without becoming a measurement). A SIMULATED value
 * must never appear in a production view.
 */
typedef enum {
    IRR_MEAS_SOURCE_MEASURED = 0,   /**< Directly measured. */
    IRR_MEAS_SOURCE_ESTIMATED = 1,  /**< Derived estimate. */
    IRR_MEAS_SOURCE_CONFIGURED = 2, /**< Operator/configured value. */
    IRR_MEAS_SOURCE_SIMULATED = 3   /**< Simulator-only value. */
} irr_measurement_source_t;

/** @brief Validity of a typed measurement. */
typedef enum {
    IRR_VALIDITY_VALID = 0,      /**< Usable. */
    IRR_VALIDITY_STALE = 1,      /**< Too old for the channel window. */
    IRR_VALIDITY_INVALID = 2,    /**< Conversion/electrical failure. */
    IRR_VALIDITY_UNSUPPORTED = 3,/**< Channel absent. */
    IRR_VALIDITY_UNKNOWN = 4     /**< Not established. */
} irr_validity_t;

/**
 * @brief A typed measurement with identity and provenance.
 *
 * Carries device/sensor/series identity, scaled value/unit, calibration
 * revision, provenance/validity, sample age, boot context and uncertainty.
 * Remote monotonic timestamps are never interpreted as WC uptime.
 */
typedef struct {
    uint32_t device_id;              /**< Immutable device serial. */
    uint16_t sensor_id;              /**< Physical sensor/channel. */
    uint16_t series_id;              /**< Measurement series (history key). */
    int64_t value;                   /**< Scaled value = value * 10^scale. */
    int32_t scale;                   /**< Power-of-ten exponent. */
    uint16_t unit;                   /**< Unit code (see irr_unit_t). */
    uint32_t calibration_revision;   /**< Calibration revision used. */
    irr_measurement_source_t source; /**< Provenance. */
    irr_validity_t validity;         /**< Validity. */
    int64_t sample_age_us;           /**< Age at observation (monotonic). */
    uint32_t boot_id;                /**< Node boot/session context. */
    uint64_t uncertainty;            /**< Scaled absolute uncertainty, 0 = none. */
} irr_measurement_t;

/**
 * @brief A scaled telemetry value with capture time and quality.
 *
 * physical = value * 10^scale in the documented unit (e.g. mV, mA, Pa,
 * microlitres, permille). Timestamp is the monotonic capture instant; a value
 * whose timestamp is older than the channel validity window is reported
 * STALE, never silently re-used.
 */
typedef struct {
    int32_t value;         /**< Scaled magnitude. */
    int32_t scale;         /**< Power-of-ten exponent. */
    irr_quality_t quality; /**< Quality flag. */
    int64_t timestamp_us;  /**< Monotonic capture instant. */
} irr_telemetry_t;

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_CONTROL_QUALITY_H */
