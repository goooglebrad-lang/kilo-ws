#include "sim/world/flow_meter.h"

namespace irr {

void FlowMeter::init(double liters_per_pulse)
{
    liters_per_pulse_ = liters_per_pulse > 0.0 ? liters_per_pulse : 1.0;
    accumulator_ = 0.0;
    pulses_ = 0;
}

void FlowMeter::step(double dt, double flow_lps)
{
    if (dt <= 0.0 || flow_lps <= 0.0) {
        return;
    }
    accumulator_ += flow_lps * dt;
    while (accumulator_ >= liters_per_pulse_) {
        accumulator_ -= liters_per_pulse_;
        pulses_++;
    }
}

uint64_t FlowMeter::pulses() const
{
    return pulses_;
}

double FlowMeter::measured_volume() const
{
    return static_cast<double>(pulses_) * liters_per_pulse_;
}

double FlowMeter::residual_liters() const
{
    return accumulator_;
}

} /* namespace irr */
