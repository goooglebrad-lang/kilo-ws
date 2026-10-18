#include "sim/world/system.h"

namespace irr {

void HydraulicSystem::init(double tank_capacity_l, double pump_max_lps,
                           double prime_s, double coast_s,
                           double liters_per_pulse)
{
    tank_.init(tank_capacity_l);
    pump_.init(pump_max_lps, prime_s, coast_s);
    valve_.init(true);
    meter_.init(liters_per_pulse);

    pump_on_ = false;
    initial_volume_ = tank_.volume();
    total_inflow_ = 0.0;
    total_outflow_ = 0.0;
    pump_fault_ = false;
    fault_leak_ = 0.0;
    flow_lps_ = 0.0;
}

void HydraulicSystem::set_pump(bool on)
{
    pump_on_ = on;
}

void HydraulicSystem::set_valve(bool open)
{
    valve_.set_open(open);
}

double HydraulicSystem::add_water(double liters)
{
    double overflow = tank_.add(liters);
    total_inflow_ += liters - overflow;
    return liters - overflow;
}

void HydraulicSystem::set_fault_leak_lps(double leak)
{
    fault_leak_ = leak > 0.0 ? leak : 0.0;
}

void HydraulicSystem::apply(const FaultInjector &faults)
{
    pump_fault_ = faults.active(FaultScope::Electrical, 0);
    valve_.set_leak_lps(faults.active(FaultScope::Hydraulic, 0) ? fault_leak_ : 0.0);
}

void HydraulicSystem::step(double dt)
{
    if (dt <= 0.0) {
        return;
    }

    pump_.set_on(pump_on_ && !pump_fault_);
    pump_.step(dt);

    double pass = valve_.pass_lps(pump_.flow_lps());
    double max_by_tank = tank_.volume() / dt;
    double flow = pass < max_by_tank ? pass : max_by_tank;

    double removed = tank_.remove(flow * dt);
    meter_.step(dt, removed / dt);
    total_outflow_ += removed;
    flow_lps_ = removed / dt;
}

double HydraulicSystem::tank_volume() const
{
    return tank_.volume();
}

double HydraulicSystem::total_outflow() const
{
    return total_outflow_;
}

uint64_t HydraulicSystem::pulses() const
{
    return meter_.pulses();
}

double HydraulicSystem::mass_balance_residual() const
{
    return (initial_volume_ + total_inflow_) - (tank_.volume() + total_outflow_);
}

double HydraulicSystem::flow_lps() const
{
    return flow_lps_;
}

} /* namespace irr */
