// Requirements: SIM-T-006
#include <cmath>

#include "unity.h"

#include "sim/world/flow_meter.h"
#include "sim/world/pipe.h"
#include "sim/world/pump.h"
#include "sim/world/soil.h"
#include "sim/world/system.h"
#include "sim/world/tank.h"
#include "sim/world/valve.h"

using namespace irr;

extern "C" void setUp(void) {}
extern "C" void tearDown(void) {}

static bool near(double a, double b, double eps)
{
    return std::fabs(a - b) <= eps;
}

static void test_tank_conservation(void)
{
    Tank t;
    t.init(10.0);
    TEST_ASSERT_EQUAL_DOUBLE(0.0, t.volume());

    TEST_ASSERT_EQUAL_DOUBLE(0.0, t.add(5.0));
    TEST_ASSERT_EQUAL_DOUBLE(5.0, t.volume());

    TEST_ASSERT_EQUAL_DOUBLE(2.0, t.add(7.0)); /* overflow rejected */
    TEST_ASSERT_EQUAL_DOUBLE(10.0, t.volume());

    TEST_ASSERT_EQUAL_DOUBLE(3.0, t.remove(3.0));
    TEST_ASSERT_EQUAL_DOUBLE(7.0, t.volume());

    TEST_ASSERT_EQUAL_DOUBLE(7.0, t.remove(100.0)); /* clamped */
    TEST_ASSERT_EQUAL_DOUBLE(0.0, t.volume());
}

static void test_pipe_pressure_dynamics(void)
{
    Pipe p;
    p.init(10.0); /* 10 Pa*s/L */
    TEST_ASSERT_EQUAL_DOUBLE(10.0, p.flow_lps(100.0, 0.0));
    TEST_ASSERT_EQUAL_DOUBLE(5.0, p.flow_lps(50.0, 0.0));
    TEST_ASSERT_EQUAL_DOUBLE(0.0, p.flow_lps(0.0, 100.0)); /* reverse blocked */
}

static void test_pump_priming_coast(void)
{
    Pump p;
    p.init(10.0, 1.0, 1.0);

    p.set_on(true);
    TEST_ASSERT_TRUE(p.priming());
    p.step(0.5);
    TEST_ASSERT_EQUAL_DOUBLE(5.0, p.flow_lps()); /* half-way prime */
    p.step(0.5);
    TEST_ASSERT_EQUAL(PumpState::Running, p.state());
    TEST_ASSERT_EQUAL_DOUBLE(10.0, p.flow_lps());

    p.set_on(false);
    TEST_ASSERT_TRUE(p.coasting());
    p.step(0.5);
    TEST_ASSERT_EQUAL_DOUBLE(5.0, p.flow_lps()); /* half-way coast */
    p.step(0.5);
    TEST_ASSERT_EQUAL(PumpState::Off, p.state());
    TEST_ASSERT_EQUAL_DOUBLE(0.0, p.flow_lps());
}

static void test_flow_meter_pulse_resolution(void)
{
    FlowMeter m;
    m.init(0.25); /* 0.25 L per pulse */

    m.step(1.0, 1.0); /* 1 L */
    TEST_ASSERT_EQUAL_UINT64(4, m.pulses());
    TEST_ASSERT_EQUAL_DOUBLE(1.0, m.measured_volume());
    TEST_ASSERT_EQUAL_DOUBLE(0.0, m.residual_liters());

    m.step(1.0, 0.1); /* 0.1 L: no full pulse */
    TEST_ASSERT_EQUAL_UINT64(4, m.pulses());
    TEST_ASSERT_EQUAL_DOUBLE(0.1, m.residual_liters());
}

static void test_system_conservation(void)
{
    HydraulicSystem s;
    s.init(10.0, 2.0, 0.0, 0.0, 0.1);
    TEST_ASSERT_EQUAL_DOUBLE(10.0, s.add_water(10.0));

    s.set_pump(true);
    s.set_valve(true);
    s.step(1.0);
    TEST_ASSERT_EQUAL_DOUBLE(8.0, s.tank_volume());
    s.step(1.0);
    TEST_ASSERT_EQUAL_DOUBLE(6.0, s.tank_volume());
    TEST_ASSERT_TRUE(near(0.0, s.mass_balance_residual(), 1e-9));

    /* Drain fully: pump cannot create water from an empty tank. */
    for (int i = 0; i < 20; i++) {
        s.step(0.5);
    }
    TEST_ASSERT_EQUAL_DOUBLE(0.0, s.tank_volume());
    TEST_ASSERT_TRUE(near(10.0, s.total_outflow(), 1e-9));
    TEST_ASSERT_TRUE(near(0.0, s.mass_balance_residual(), 1e-9));
}

static void test_integration_convergence(void)
{
    /* First-order drain: dM/dt = -k M, M(0) = 1, analytic M(2) = e^-1. */
    const double k = 0.5;
    const double analytic = std::exp(-k * 2.0);

    double coarse = 1.0;
    for (int i = 0; i < 20; i++) {
        coarse += (-k * coarse) * 0.1;
    }
    double fine = 1.0;
    for (int i = 0; i < 200; i++) {
        fine += (-k * fine) * 0.01;
    }
    double finest = 1.0;
    for (int i = 0; i < 2000; i++) {
        finest += (-k * finest) * 0.001;
    }

    TEST_ASSERT_TRUE(std::fabs(fine - finest) < std::fabs(coarse - finest));
    TEST_ASSERT_TRUE(std::fabs(finest - analytic) < 1e-3);
}

static void test_soil_bounds(void)
{
    Soil s;
    s.init(2.0, 0.1, 0.05);
    s.step(0.0, 0.0);
    for (int i = 0; i < 100; i++) {
        s.step(0.1, 5.0); /* heavy inflow */
    }
    TEST_ASSERT_TRUE(s.saturated());
    TEST_ASSERT_EQUAL_DOUBLE(2.0, s.moisture()); /* never exceeds capacity */

    Soil s2;
    s2.init(2.0, 0.1, 0.05);
    for (int i = 0; i < 100; i++) {
        s2.step(0.1, 0.0); /* no inflow */
    }
    TEST_ASSERT_TRUE(s2.dry());
    TEST_ASSERT_EQUAL_DOUBLE(0.0, s2.moisture()); /* never negative */
}

static void test_parallel_valve_fault_unobservable(void)
{
    /* Two parallel valves; a single downstream meter sees only the total. */
    double inlet = 2.0;

    Valve v1;
    v1.init(true);
    Valve v2;
    v2.init(true);

    /* Case A: leak on v1. */
    v1.set_leak_lps(0.5);
    double total_a = v1.pass_lps(inlet) + v2.pass_lps(inlet);

    /* Case B: identical leak on v2. */
    v1.set_leak_lps(0.0);
    v2.set_leak_lps(0.5);
    double total_b = v1.pass_lps(inlet) + v2.pass_lps(inlet);

    TEST_ASSERT_EQUAL_DOUBLE(0.5, total_a);
    TEST_ASSERT_EQUAL_DOUBLE(0.5, total_b);
    /* Same aggregate: the leaking valve is unobservable from total flow. */
    TEST_ASSERT_EQUAL_DOUBLE(total_a, total_b);
}

static void test_system_fault_inputs(void)
{
    HydraulicSystem s;
    s.init(10.0, 2.0, 0.0, 0.0, 0.1);
    s.add_water(10.0);
    s.set_pump(true);
    s.set_valve(true);
    s.set_fault_leak_lps(0.3);

    FaultInjector faults;
    s.apply(faults);
    s.step(1.0);
    TEST_ASSERT_EQUAL_DOUBLE(8.0, s.tank_volume()); /* no fault */

    /* Electrical fault: pump forced off. */
    faults.inject(FaultScope::Electrical, 0);
    s.apply(faults);
    s.step(1.0);
    TEST_ASSERT_EQUAL_DOUBLE(8.0, s.tank_volume()); /* no further flow */

    /* Clear electrical; hydraulic fault leaks through closed valve. */
    faults.clear_all();
    faults.inject(FaultScope::Hydraulic, 0);
    s.set_valve(false);
    s.apply(faults);
    double before = s.tank_volume();
    s.step(1.0);
    TEST_ASSERT_TRUE(near(0.3, before - s.tank_volume(), 1e-9));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_tank_conservation);
    RUN_TEST(test_pipe_pressure_dynamics);
    RUN_TEST(test_pump_priming_coast);
    RUN_TEST(test_flow_meter_pulse_resolution);
    RUN_TEST(test_system_conservation);
    RUN_TEST(test_integration_convergence);
    RUN_TEST(test_soil_bounds);
    RUN_TEST(test_parallel_valve_fault_unobservable);
    RUN_TEST(test_system_fault_inputs);
    return UNITY_END();
}
