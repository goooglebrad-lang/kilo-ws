#ifndef IRR_SIM_WORLD_SENSORS_H
#define IRR_SIM_WORLD_SENSORS_H

/**
 * @file sensors.h
 * @brief Telemetry channel catalog: raw and calibrated values with capability
 *        and quality.
 *
 * @req SIM-T-006
 *
 * Each channel is calibrated independently (calibrated = raw * gain num/den +
 * offset); a read reports VALID only for a supported channel with a sample fresh
 * enough to be inside the validity window, otherwise STALE or UNSUPPORTED.
 * Quality is derived from inputs, never from model ground truth.
 */

#include <cstdint>

#include "shared/control/quality.h"

namespace irr {

/** @brief Number of telemetry channels available in a Sensors instance. */
#define IRR_SENSOR_MAX_CHANNELS 32

/**
 * @brief Fixed-size telemetry channel catalog with per-channel calibration.
 *
 * Each channel carries its own support flag, calibration and last raw sample;
 * reads derive quality from those inputs.
 */
class Sensors {
public:
    /**
     * @brief Initialize all channels (unsupported, identity calibration, zero
     *        sample) and set the staleness window.
     * @param validity_window_us  Maximum sample age considered fresh, in
     *                            microseconds.
     */
    void init(int64_t validity_window_us);

    /**
     * @brief Mark a channel supported or unsupported.
     * @param ch         Channel index; out-of-range indices are ignored.
     * @param supported  Capability flag.
     */
    void set_supported(int ch, bool supported);

    /**
     * @brief Set a channel's affine calibration.
     * @param ch         Channel index; out-of-range indices are ignored.
     * @param gain_num   Calibration gain numerator.
     * @param gain_den   Calibration gain denominator; zero is stored as 1.
     * @param offset     Calibration offset added after scaling.
     * @param scale      Unit scale reported by reads.
     */
    void set_calibration(int ch, int32_t gain_num, int32_t gain_den,
                         int32_t offset, int32_t scale);

    /**
     * @brief Store a raw sample and its acquisition time.
     * @param ch      Channel index; out-of-range indices are ignored.
     * @param raw     Raw (uncalibrated) value.
     * @param now_us  Sample timestamp in microseconds.
     */
    void set_raw(int ch, int32_t raw, int64_t now_us);

    /**
     * @brief Read a channel's calibrated value with derived quality.
     * @param ch      Channel index.
     * @param now_us  Current time in microseconds, used for staleness.
     * @return        Telemetry value: UNSUPPORTED for an unsupported or
     *                out-of-range channel, STALE when the sample is older than
     *                the validity window, otherwise VALID with the calibrated
     *                value and stored scale.
     */
    irr_telemetry_t read(int ch, int64_t now_us) const;

private:
    struct Channel {
        bool supported;       /**< Channel capability flag. */
        int32_t gain_num;     /**< Calibration gain numerator. */
        int32_t gain_den;     /**< Calibration gain denominator (never zero). */
        int32_t offset;       /**< Calibration offset. */
        int32_t scale;        /**< Unit scale reported by reads. */
        int32_t raw;          /**< Last raw sample. */
        int64_t timestamp_us; /**< Last sample timestamp in microseconds. */
    };

    Channel channels_[IRR_SENSOR_MAX_CHANNELS];
    int64_t validity_window_us_;
};

} /* namespace irr */

#endif /* IRR_SIM_WORLD_SENSORS_H */
