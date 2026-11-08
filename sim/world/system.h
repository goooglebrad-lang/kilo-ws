#ifndef IRR_SIM_WORLD_SYSTEM_H
#define IRR_SIM_WORLD_SYSTEM_H

/**
 * @file system.h
 * @brief Minimal closed hydraulic path for conservation checks.
 *
 * @req SIM-T-006
 *
 * tank (source) -> pump -> valve -> flow meter -> outlet.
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

/**
 * @brief Closed tank/pump/valve/flow-meter path for mass conservation checks.
 */
class HydraulicSystem {
public:
    /**
     * @brief Configure the components and reset all accumulators.
     * @param tank_capacity_l     Tank capacity in liters.
     * @param pump_max_lps        Pump maximum flow in L/s.
     * @param prime_s             Pump priming time in seconds.
     * @param coast_s             Pump coasting time in seconds.
     * @param liters_per_pulse    Flow-meter pulse quantum in liters.
     */
    void init(double tank_capacity_l, double pump_max_lps, double prime_s,
              double coast_s, double liters_per_pulse);

    /**
     * @brief Command the pump on or off.
     * @param on  true to request running, false to stop.
     */
    void set_pump(bool on);
    /**
     * @brief Open or close the outlet valve.
     * @param open  true to open, false to close.
     */
    void set_valve(bool open);
    /**
     * @brief Add water to the tank, rejecting overflow.
     * @param liters  Requested volume in liters.
     * @return        Volume actually accepted in liters.
     */
    double add_water(double liters);

    /**
     * @brief Configure the leak used when the hydraulic leak fault is active.
     * @param leak  Leak flow in L/s; values <= 0 become 0.
     */
    void set_fault_leak_lps(double leak);
    /**
     * @brief Apply scoped faults to the model inputs.
     * @param faults  Fault map to read.
     *
     * @note Electrical fault 0 forces the pump off; hydraulic fault 0 enables
     *       the configured leak.
     */
    void apply(const FaultInjector &faults);

    /**
     * @brief Advance the hydraulic path by one time step.
     * @param dt  Step duration in seconds; non-positive steps are ignored.
     */
    void step(double dt);

    /**
     * @brief Current tank volume.
     * @return Volume in liters.
     */
    double tank_volume() const;
    /**
     * @brief Cumulative volume removed from the tank.
     * @return Outflow volume in liters.
     */
    double total_outflow() const;
    /**
     * @brief Cumulative flow-meter pulse count.
     * @return Number of pulses emitted.
     */
    uint64_t pulses() const;
    /**
     * @brief Mass-balance residual in liters.
     * @return  (initial + inflow) - (current tank + outflow); nominally zero.
     */
    double mass_balance_residual() const;

    /**
     * @brief Continuous flow through the meter during the last step.
     * @return Flow in L/s.
     */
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
