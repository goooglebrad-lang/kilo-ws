#ifndef IRR_SIM_WORLD_FLOW_METER_H
#define IRR_SIM_WORLD_FLOW_METER_H

/**
 * @file flow_meter.h
 * @brief Pulse-based flow capture.
 *
 * @req SIM-T-006
 *
 * Volume is accumulated and quantized into pulses of a fixed liters-per-pulse
 * size; the measured volume is pulse_count * size, so the quantization residual
 * is bounded and never silently credited as flow.
 */

#include <cstdint>

namespace irr {

/**
 * @brief Pulse-output flow meter.
 *
 * Integrates flow into an accumulator and emits a pulse for each whole
 * liters-per-pulse quantum; the residual below one quantum is retained.
 */
class FlowMeter {
public:
    /**
     * @brief Configure the meter and reset its accumulator and pulse count.
     * @param liters_per_pulse  Volume quantum per pulse; values <= 0 use 1.0.
     */
    void init(double liters_per_pulse);

    /**
     * @brief Advance the meter by one time step.
     * @param dt        Step duration in seconds; non-positive steps are ignored.
     * @param flow_lps  Flow rate in liters per second; non-positive is ignored.
     */
    void step(double dt, double flow_lps);

    /**
     * @brief Total emitted pulse count.
     * @return Emitted pulses.
     */
    uint64_t pulses() const;
    /**
     * @brief Measured volume.
     * @return Volume in liters (pulse count times quantum).
     */
    double measured_volume() const;
    /**
     * @brief Accumulated volume below one pulse quantum.
     * @return Residual volume in liters.
     */
    double residual_liters() const;

private:
    double liters_per_pulse_;
    double accumulator_;
    uint64_t pulses_;
};

} /* namespace irr */

#endif /* IRR_SIM_WORLD_FLOW_METER_H */
