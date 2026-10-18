#ifndef IRR_SIM_WORLD_FLOW_METER_H
#define IRR_SIM_WORLD_FLOW_METER_H

/*
 * Pulse-based flow capture. Volume is accumulated and quantized into pulses of
 * a fixed liters-per-pulse size; the measured volume is pulse_count * size, so
 * the quantization residual is bounded and never silently credited as flow.
 */

#include <cstdint>

namespace irr {

class FlowMeter {
public:
    void init(double liters_per_pulse);

    void step(double dt, double flow_lps);

    uint64_t pulses() const;
    double measured_volume() const;
    double residual_liters() const;

private:
    double liters_per_pulse_;
    double accumulator_;
    uint64_t pulses_;
};

} /* namespace irr */

#endif /* IRR_SIM_WORLD_FLOW_METER_H */
