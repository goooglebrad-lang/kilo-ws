/**
 * @file sensors.cpp
 * @brief Implementation of the telemetry channel catalog (see sensors.h).
 * @req SIM-T-006
 */

#include "sim/world/sensors.h"

namespace irr {

/**
 * @brief Initialize all channels and set the staleness window.
 *                            microseconds.
 */
void Sensors::init(int64_t validity_window_us)
{
    validity_window_us_ = validity_window_us;
    for (int i = 0; i < IRR_SENSOR_MAX_CHANNELS; i++) {
        channels_[i].supported = false;
        channels_[i].gain_num = 1;
        channels_[i].gain_den = 1;
        channels_[i].offset = 0;
        channels_[i].scale = 0;
        channels_[i].raw = 0;
        channels_[i].timestamp_us = 0;
    }
}

/**
 * @brief Mark a channel supported or unsupported.
 */
void Sensors::set_supported(int ch, bool supported)
{
    if (ch >= 0 && ch < IRR_SENSOR_MAX_CHANNELS) {
        channels_[ch].supported = supported;
    }
}

/**
 * @brief Set a channel's affine calibration.
 */
void Sensors::set_calibration(int ch, int32_t gain_num, int32_t gain_den,
                              int32_t offset, int32_t scale)
{
    if (ch < 0 || ch >= IRR_SENSOR_MAX_CHANNELS) {
        return;
    }
    channels_[ch].gain_num = gain_num;
    channels_[ch].gain_den = gain_den != 0 ? gain_den : 1;
    channels_[ch].offset = offset;
    channels_[ch].scale = scale;
}

/**
 * @brief Store a raw sample and its acquisition time.
 */
void Sensors::set_raw(int ch, int32_t raw, int64_t now_us)
{
    if (ch >= 0 && ch < IRR_SENSOR_MAX_CHANNELS) {
        channels_[ch].raw = raw;
        channels_[ch].timestamp_us = now_us;
    }
}

/**
 * @brief Read a channel's calibrated value with derived quality.
 */
irr_telemetry_t Sensors::read(int ch, int64_t now_us) const
{
    irr_telemetry_t out;
    out.value = 0;
    out.scale = 0;
    out.quality = IRR_QUALITY_UNSUPPORTED;
    out.timestamp_us = now_us;

    if (ch < 0 || ch >= IRR_SENSOR_MAX_CHANNELS) {
        return out;
    }
    const Channel &c = channels_[ch];
    if (!c.supported) {
        return out;
    }
    if (now_us - c.timestamp_us > validity_window_us_) {
        out.quality = IRR_QUALITY_STALE;
        out.timestamp_us = c.timestamp_us;
        return out;
    }

    int64_t calibrated = static_cast<int64_t>(c.raw) * c.gain_num / c.gain_den +
                         c.offset;
    out.value = static_cast<int32_t>(calibrated);
    out.scale = c.scale;
    out.quality = IRR_QUALITY_VALID;
    out.timestamp_us = c.timestamp_us;
    return out;
}

} /* namespace irr */
