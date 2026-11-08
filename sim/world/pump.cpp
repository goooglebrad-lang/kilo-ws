/**
 * @file pump.cpp
 * @brief Implementation of the pump ramp/state model (see pump.h).
 * @req SIM-T-006
 */

#include "sim/world/pump.h"

namespace irr {

/**
 * @brief Configure the pump and reset it to the off state.
 */
void Pump::init(double max_flow_lps, double prime_time_s, double coast_time_s)
{
    max_flow_ = max_flow_lps > 0.0 ? max_flow_lps : 0.0;
    prime_time_ = prime_time_s > 0.0 ? prime_time_s : 0.0;
    coast_time_ = coast_time_s > 0.0 ? coast_time_s : 0.0;
    ramp_ = 0.0;
    on_ = false;
    state_ = PumpState::Off;
}

/**
 * @brief Command the pump on or off.
 */
void Pump::set_on(bool on)
{
    on_ = on;
    if (on && state_ == PumpState::Off) {
        state_ = PumpState::Priming;
        ramp_ = 0.0;
    } else if (!on && state_ == PumpState::Running) {
        state_ = PumpState::Coasting;
    }
}

/**
 * @brief Advance the ramp/state machine by one time step.
 */
void Pump::step(double dt)
{
    if (dt <= 0.0) {
        return;
    }
    switch (state_) {
    case PumpState::Priming:
        if (prime_time_ > 0.0) {
            ramp_ += dt / prime_time_;
        } else {
            ramp_ = 1.0;
        }
        if (ramp_ >= 1.0) {
            ramp_ = 1.0;
            state_ = PumpState::Running;
        }
        break;
    case PumpState::Running:
        ramp_ = 1.0;
        if (!on_) {
            state_ = PumpState::Coasting;
        }
        break;
    case PumpState::Coasting:
        if (coast_time_ > 0.0) {
            ramp_ -= dt / coast_time_;
        } else {
            ramp_ = 0.0;
        }
        if (ramp_ <= 0.0) {
            ramp_ = 0.0;
            state_ = PumpState::Off;
        }
        break;
    case PumpState::Off:
        ramp_ = 0.0;
        break;
    }
}

/**
 * @brief Current flow.
 */
double Pump::flow_lps() const
{
    return max_flow_ * ramp_;
}

/**
 * @brief Current pump state.
 */
PumpState Pump::state() const
{
    return state_;
}

/**
 * @brief Test whether the pump is priming.
 */
bool Pump::priming() const
{
    return state_ == PumpState::Priming;
}

/**
 * @brief Test whether the pump is coasting.
 */
bool Pump::coasting() const
{
    return state_ == PumpState::Coasting;
}

} /* namespace irr */
