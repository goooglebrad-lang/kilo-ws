#ifndef IRR_SIM_WORLD_SENSORS_H
#define IRR_SIM_WORLD_SENSORS_H

/*
 * Telemetry channel catalog: raw and calibrated values with capability and
 * quality. Each channel is calibrated independently (calibrated = raw * gain
 * num/den + offset); a read reports VALID only for a supported channel with a
 * sample fresh enough to be inside the validity window, otherwise STALE or
 * UNSUPPORTED. Quality is derived from inputs, never from model ground truth.
 */

#include <cstdint>

#include "shared/control/quality.h"

namespace irr {

#define IRR_SENSOR_MAX_CHANNELS 32

class Sensors {
public:
    void init(int64_t validity_window_us);

    void set_supported(int ch, bool supported);
    void set_calibration(int ch, int32_t gain_num, int32_t gain_den,
                         int32_t offset, int32_t scale);
    void set_raw(int ch, int32_t raw, int64_t now_us);

    irr_telemetry_t read(int ch, int64_t now_us) const;

private:
    struct Channel {
        bool supported;
        int32_t gain_num;
        int32_t gain_den;
        int32_t offset;
        int32_t scale;
        int32_t raw;
        int64_t timestamp_us;
    };

    Channel channels_[IRR_SENSOR_MAX_CHANNELS];
    int64_t validity_window_us_;
};

} /* namespace irr */

#endif /* IRR_SIM_WORLD_SENSORS_H */
