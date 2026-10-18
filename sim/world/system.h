#ifndef IRR_SIM_WORLD_SYSTEM_H
#define IRR_SIM_WORLD_SYSTEM_H

/*
 * Minimal closed hydraulic path for conservation checks:
 *   tank (source) -> pump -> valve -> flow meter -> outlet.
 *
 * Water drawn from the tank equals water metered out, so the mass-balance
 * residual stays at zero regardless of pump transients, valve gating or pulse
 * quantization. Faults are applied as model inputs (forced-off pump, valve
 * leak), never by rewriting firmware diagnosis flags.
 */

#include <cstdint>

#include "sim/world/fault.h"
#include "sim/world/flow_meter.h"
#include "sim/world/pump.h"
#include "sim/world/tank.h"
#include "sim/world/valve.h"

namespace irr {

class HydraulicSystem {
public:
    void init(double tank_capacity_l, double pump_max_lps, double prime_s,
              double coast_s, double liters_per_pulse);

    void set_pump(bool on);
    void set_valve(bool open);
    double add_water(double liters); /* returns accepted volume */

    void set_fault_leak_lps(double leak);
    void apply(const FaultInjector &faults);

    void step(double dt);

    double tank_volume() const;
    double total_outflow() const;
    uint64_t pulses() const;
    double mass_balance_residual() const;

    /* Continuous flow through the meter during the last step (L/s). */
    double flow_lps() const;

private:
    Tank tank_;
    Pump pump_;
    Valve valve_;
    FlowMeter meter_;

    bool pump_on_;
    double initial_volume_;
    double total_inflow_;
    double total_outflow_;
    bool pump_fault_;
    double fault_leak_;
    double flow_lps_;
};

} /* namespace irr */

#endif /* IRR_SIM_WORLD_SYSTEM_H */
