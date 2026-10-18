#include "unity.h"

#include <cmath>

extern "C" {
#include "controllers/pc/pc_controller.h"
}

#include "sim/world/system.h"

static const int64_t PRIME_US = 1500000;
static const int64_t COAST_US = 1000000;

static irr_telemetry_t mk(int32_t v, int32_t scale, irr_quality_t q)
{
    irr_telemetry_t t;
    t.value = v;
    t.scale = scale;
    t.quality = q;
    t.timestamp_us = 0;
    return t;
}

static irr_pc_config_t cfg()
{
    irr_pc_config_t c;
    irr_pc_config_default(&c);
    return c;
}

static irr_pc_inputs_t base(int64_t now)
{
    irr_pc_inputs_t in;
    in.pressure_in_pa = mk(300000, 0, IRR_QUALITY_VALID);
    in.pressure_out_pa = mk(300000, 0, IRR_QUALITY_VALID);
    in.flow_lps = mk(500, -3, IRR_QUALITY_VALID);
    in.tank_level = mk(1000, 0, IRR_QUALITY_VALID);
    in.main_pump_current_ma = mk(2000, 0, IRR_QUALITY_VALID);
    in.reserve_pump_current_ma = mk(0, 0, IRR_QUALITY_VALID);
    in.main_pump_failed = false;
    in.reserve_pump_failed = false;
    in.reserve_pump_installed = true;
    in.valve_open_feedback = false;
    in.vc_open = false;
    in.enclosure_wet = false;
    in.flow_pulses = 0;
    in.flow_sensor_ok = true;
    in.isolation_available = true;
    in.isolation_verified = true;
    in.standalone_mode = false;
    in.now_us = now;
    return in;
}

static void advance_prime(irr_pc_t *pc, irr_pc_outputs_t *out)
{
    irr_pc_inputs_t in = base(PRIME_US);
    irr_pc_step(pc, &in, out);
}

extern "C" void setUp(void) {}
extern "C" void tearDown(void) {}

static void test_normal_bringup_completes(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    irr_pc_reset(&pc, 0);

    irr_pc_order_t o;
    o.valve_index = 0;
    o.volume_ul = 5000; /* 10 pulses */
    o.deadline = 100000000;
    o.permit_expiry = 100000000;
    TEST_ASSERT_TRUE(irr_pc_start(&pc, &o, 0));

    irr_pc_outputs_t out;
    irr_pc_inputs_t in;
    int64_t now = 0;

    advance_prime(&pc, &out);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_DELIVERING, out.state);
    TEST_ASSERT_TRUE(out.pump_on);
    TEST_ASSERT_TRUE(out.valve_open);

    /* Deliver 10 pulses. */
    for (int i = 0; i < 10; i++) {
        now += 1000;
        in = base(now);
        in.flow_pulses = (uint64_t)(i + 1);
        irr_pc_step(&pc, &in, &out);
    }
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_COASTING, out.state);
    TEST_ASSERT_FALSE(out.pump_on);
    TEST_ASSERT_FALSE(out.valve_open);

    /* Coast to zero flow, then settle. */
    now += COAST_US;
    in = base(now);
    in.flow_pulses = 10;
    in.flow_lps = mk(0, -3, IRR_QUALITY_VALID);
    irr_pc_step(&pc, &in, &out);

    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_STOPPED, out.state);
    TEST_ASSERT_TRUE(out.dose_complete);
    TEST_ASSERT_TRUE(out.stop_verified);
    TEST_ASSERT_EQUAL_UINT64(5000, out.dose_ul);
    TEST_ASSERT_EQUAL_UINT64(10, out.lifetime_pulses);
}

static void test_terminal_stop_fences_restart(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    irr_pc_reset(&pc, 0);

    irr_pc_order_t o;
    o.valve_index = 0;
    o.volume_ul = 5000;
    o.deadline = 100000000;
    o.permit_expiry = 100000000;
    irr_pc_start(&pc, &o, 0);

    irr_pc_outputs_t out;
    irr_pc_inputs_t in;
    irr_pc_stop(&pc, 0); /* terminal stop while delivering */
    /* stop() -> COASTING; run coast out to STOPPED. */
    in = base(COAST_US);
    in.flow_lps = mk(0, -3, IRR_QUALITY_VALID);
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_STOPPED, out.state);
    TEST_ASSERT_FALSE(out.dose_complete); /* stopped before target (SC062) */

    /* A stale START after terminal stop is fenced (SC62). */
    TEST_ASSERT_FALSE(irr_pc_start(&pc, &o, COAST_US + 1));
}

static void test_renewal_at_expiry_rejected(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    irr_pc_reset(&pc, 0);

    irr_pc_order_t o;
    o.valve_index = 0;
    o.volume_ul = 100000;
    o.deadline = 100000000;
    o.permit_expiry = 10000;
    irr_pc_start(&pc, &o, 0);

    /* Renewal exactly at expiry: expiry wins, no reactivation (SC63). */
    TEST_ASSERT_FALSE(irr_pc_renew(&pc, 20000, 10000));

    irr_pc_outputs_t out;
    irr_pc_inputs_t in = base(10000);
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_STOPPED, out.state);
    TEST_ASSERT_FALSE(out.pump_on);
}

static void test_reserve_pump_once_preserves_dose(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    irr_pc_reset(&pc, 0);

    irr_pc_order_t o;
    o.valve_index = 0;
    o.volume_ul = 10000;
    o.deadline = 100000000;
    o.permit_expiry = 100000000;
    irr_pc_start(&pc, &o, 0);

    irr_pc_outputs_t out;
    irr_pc_inputs_t in;
    advance_prime(&pc, &out);

    /* Partial dose (3 pulses), then verified main-pump failure. */
    in = base(PRIME_US + 1000);
    in.flow_pulses = 3;
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_DELIVERING, out.state);
    TEST_ASSERT_EQUAL_INT(IRR_PC_PUMP_MAIN, out.pump_sel);

    in.main_pump_failed = true;
    in.flow_pulses = 3;
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_PC_PUMP_RESERVE, out.pump_sel);
    TEST_ASSERT_FALSE(out.fault_latched);
    /* Cumulative dose is preserved across the pump change (SC61). */
    TEST_ASSERT_EQUAL_UINT64(3, out.dose_pulses);

    /* Continue on reserve to completion. */
    for (int i = 4; i <= 20; i++) {
        in.flow_pulses = (uint64_t)i;
        irr_pc_step(&pc, &in, &out);
    }
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_COASTING, out.state);
    TEST_ASSERT_EQUAL_UINT64(20, out.dose_pulses);
}

static void test_both_pumps_failed_no_restart_loop(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    irr_pc_reset(&pc, 0);

    irr_pc_order_t o;
    o.valve_index = 0;
    o.volume_ul = 10000;
    o.deadline = 100000000;
    o.permit_expiry = 100000000;
    irr_pc_start(&pc, &o, 0);

    irr_pc_outputs_t out;
    irr_pc_inputs_t in;
    advance_prime(&pc, &out);

    /* Reserve also already failed -> immediate pump fault, no loop. */
    in = base(PRIME_US + 1000);
    in.flow_pulses = 1;
    in.main_pump_failed = true;
    in.reserve_pump_failed = true;
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_FAULT, out.state);
    TEST_ASSERT_EQUAL_INT(IRR_PC_FAULT_PUMP, out.fault);
    TEST_ASSERT_FALSE(out.pump_on);
}

static void test_no_reserve_on_low_flow(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    irr_pc_reset(&pc, 0);

    irr_pc_order_t o;
    o.valve_index = 0;
    o.volume_ul = 10000;
    o.deadline = 100000000;
    o.permit_expiry = 100000000;
    irr_pc_start(&pc, &o, 0);

    irr_pc_outputs_t out;
    irr_pc_inputs_t in;
    advance_prime(&pc, &out);

    /* Low flow / invalid pressure is a hydraulic symptom, not a pump-failure
     * signal: no automatic reserve trial (SC65). */
    in = base(PRIME_US + 1000);
    in.flow_lps = mk(0, -3, IRR_QUALITY_VALID);
    in.pressure_in_pa = mk(100000, 0, IRR_QUALITY_INVALID);
    irr_pc_step(&pc, &in, &out);

    TEST_ASSERT_EQUAL_INT(IRR_PC_PUMP_MAIN, out.pump_sel);
    TEST_ASSERT_FALSE(out.fault_latched);
}

static void test_empty_tank_inhibit(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    irr_pc_reset(&pc, 0);

    irr_pc_order_t o;
    o.valve_index = 0;
    o.volume_ul = 10000;
    o.deadline = 100000000;
    o.permit_expiry = 100000000;
    irr_pc_start(&pc, &o, 0);

    irr_pc_outputs_t out;
    irr_pc_inputs_t in = base(0);
    in.tank_level = mk(40, 0, IRR_QUALITY_VALID); /* below 50 permille */
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_FAULT, out.state);
    TEST_ASSERT_EQUAL_INT(IRR_PC_FAULT_EMPTY_TANK, out.fault);
    TEST_ASSERT_FALSE(out.pump_on); /* never pumped */
}

static void test_blockage(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    irr_pc_reset(&pc, 0);

    irr_pc_order_t o;
    o.valve_index = 0;
    o.volume_ul = 100000;
    o.deadline = 100000000;
    o.permit_expiry = 100000000;
    irr_pc_start(&pc, &o, 0);

    irr_pc_outputs_t out;
    irr_pc_inputs_t in;
    advance_prime(&pc, &out);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_DELIVERING, out.state);

    in = base(PRIME_US + 1000);
    in.pressure_in_pa = mk(800000, 0, IRR_QUALITY_VALID); /* > 700000 */
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_FAULT, out.state);
    TEST_ASSERT_EQUAL_INT(IRR_PC_FAULT_BLOCKAGE, out.fault);
    TEST_ASSERT_FALSE(out.pump_on);
}

static void test_pressure_disagreement_and_exclusion(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    irr_pc_reset(&pc, 0);

    irr_pc_order_t o;
    o.valve_index = 0;
    o.volume_ul = 100000;
    o.deadline = 100000000;
    o.permit_expiry = 100000000;
    irr_pc_start(&pc, &o, 0);

    irr_pc_outputs_t out;
    irr_pc_inputs_t in;
    advance_prime(&pc, &out);

    /* 300000 vs 250000 -> 50000 Pa > 5% of 600000 (30000): fault. */
    in = base(PRIME_US + 1000);
    in.pressure_in_pa = mk(300000, 0, IRR_QUALITY_VALID);
    in.pressure_out_pa = mk(250000, 0, IRR_QUALITY_VALID);
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_PC_FAULT_PRESSURE, out.fault);

    /* Common-cause exclusion: one invalid channel cannot fabricate a fault. */
    irr_pc_reset(&pc, 0);
    irr_pc_start(&pc, &o, 0);
    advance_prime(&pc, &out);
    in = base(PRIME_US + 1000);
    in.pressure_in_pa = mk(250000, 0, IRR_QUALITY_INVALID);
    in.pressure_out_pa = mk(250000, 0, IRR_QUALITY_VALID);
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_NOT_EQUAL(IRR_PC_FAULT_PRESSURE, out.fault);
}

static void test_flow_sensor_fail_no_volume_claim(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    irr_pc_reset(&pc, 0);

    irr_pc_order_t o;
    o.valve_index = 0;
    o.volume_ul = 100000;
    o.deadline = 100000000;
    o.permit_expiry = 100000000;
    irr_pc_start(&pc, &o, 0);

    irr_pc_outputs_t out;
    irr_pc_inputs_t in;
    advance_prime(&pc, &out);

    in = base(PRIME_US + 1000);
    in.flow_pulses = 100;
    in.flow_sensor_ok = false;
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_PC_FAULT_SENSOR, out.fault);
    TEST_ASSERT_FALSE(out.dose_complete);
}

static void test_enclosure_wet(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    irr_pc_reset(&pc, 0);

    irr_pc_outputs_t out;
    irr_pc_inputs_t in = base(0);
    in.enclosure_wet = true;
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_PC_FAULT_WET, out.fault);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_FAULT, out.state);
}

static void test_sustained_post_stop_flow_locks_out(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    irr_pc_reset(&pc, 0);

    irr_pc_order_t o;
    o.valve_index = 0;
    o.volume_ul = 5000;
    o.deadline = 100000000;
    o.permit_expiry = 100000000;
    irr_pc_start(&pc, &o, 0);

    irr_pc_outputs_t out;
    irr_pc_inputs_t in;
    advance_prime(&pc, &out);
    for (int i = 0; i < 10; i++) {
        in = base(PRIME_US + (i + 1) * 1000);
        in.flow_pulses = (uint64_t)(i + 1);
        irr_pc_step(&pc, &in, &out);
    }
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_COASTING, out.state);

    /* Flow still present at the end of the coast envelope -> LOCKED_OUT. */
    in = base(PRIME_US + 10 * 1000 + COAST_US);
    in.flow_pulses = 10;
    in.flow_lps = mk(500, -3, IRR_QUALITY_VALID);
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_PC_FAULT_LEAK, out.fault);
    TEST_ASSERT_TRUE(out.resource_locked);
    TEST_ASSERT_FALSE(out.dose_complete);
}

static void test_stuck_open(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    irr_pc_reset(&pc, 0);

    irr_pc_order_t o;
    o.valve_index = 0;
    o.volume_ul = 5000;
    o.deadline = 100000000;
    o.permit_expiry = 100000000;
    irr_pc_start(&pc, &o, 0);

    irr_pc_outputs_t out;
    irr_pc_inputs_t in;
    advance_prime(&pc, &out);
    for (int i = 0; i < 10; i++) {
        in = base(PRIME_US + (i + 1) * 1000);
        in.flow_pulses = (uint64_t)(i + 1);
        irr_pc_step(&pc, &in, &out);
    }
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_COASTING, out.state);

    /* VC stuck open with unintended flow while coasting. */
    in = base(PRIME_US + 10 * 1000 + 1000);
    in.flow_pulses = 10;
    in.vc_open = true;
    in.flow_lps = mk(500, -3, IRR_QUALITY_VALID);
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_PC_FAULT_STUCK_OPEN, out.fault);
}

static void test_stuck_closed(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    irr_pc_reset(&pc, 0);

    irr_pc_order_t o;
    o.valve_index = 0;
    o.volume_ul = 100000;
    o.deadline = 100000000;
    o.permit_expiry = 100000000;
    irr_pc_start(&pc, &o, 0);

    irr_pc_outputs_t out;
    irr_pc_inputs_t in;
    advance_prime(&pc, &out);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_DELIVERING, out.state);

    in = base(PRIME_US + 1000);
    in.flow_lps = mk(0, -3, IRR_QUALITY_VALID);
    in.pressure_in_pa = mk(200000, 0, IRR_QUALITY_VALID); /* low, not blockage */
    in.pressure_out_pa = mk(200000, 0, IRR_QUALITY_VALID); /* consistent */
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_PC_FAULT_STUCK_CLOSED, out.fault);
}

static void test_infeasible_dose_rejected(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    irr_pc_reset(&pc, 0);

    irr_pc_order_t o;
    o.valve_index = 0;
    o.volume_ul = 100; /* below one 500 ul pulse */
    o.deadline = 100000000;
    o.permit_expiry = 100000000;
    TEST_ASSERT_FALSE(irr_pc_start(&pc, &o, 0));

    /* Expired permit is also rejected before actuation. */
    o.volume_ul = 10000;
    o.deadline = 1000;
    o.permit_expiry = 1000;
    TEST_ASSERT_FALSE(irr_pc_start(&pc, &o, 1000));
}

static void test_standalone_isolation_lockout(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    irr_pc_reset(&pc, 0);

    irr_pc_order_t o;
    o.valve_index = 0;
    o.volume_ul = 10000;
    o.deadline = 100000000;
    o.permit_expiry = 100000000;
    irr_pc_start(&pc, &o, 0);

    irr_pc_outputs_t out;
    irr_pc_inputs_t in = base(0);
    in.standalone_mode = true;
    in.isolation_available = false;
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_PC_FAULT_ISOLATION, out.fault);
    TEST_ASSERT_TRUE(out.needs_manual_intervention);
    TEST_ASSERT_FALSE(out.stop_verified);
}

static void test_lifetime_meter_never_resets(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    irr_pc_reset(&pc, 0);

    irr_pc_order_t o;
    o.valve_index = 0;
    o.volume_ul = 5000;
    o.deadline = 100000000;
    o.permit_expiry = 100000000;
    irr_pc_start(&pc, &o, 0);

    irr_pc_outputs_t out;
    irr_pc_inputs_t in;
    advance_prime(&pc, &out);
    for (int i = 0; i < 10; i++) {
        in = base(PRIME_US + (i + 1) * 1000);
        in.flow_pulses = (uint64_t)(i + 1);
        irr_pc_step(&pc, &in, &out);
    }
    in = base(PRIME_US + 10 * 1000 + COAST_US);
    in.flow_pulses = 10;
    in.flow_lps = mk(0, -3, IRR_QUALITY_VALID);
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_UINT64(10, out.lifetime_pulses);

    /* A second cycle must not reset the cumulative meter. */
    irr_pc_reset(&pc, 0);
    irr_pc_start(&pc, &o, 0);
    in = base(PRIME_US);
    in.flow_pulses = 10; /* physical meter still at 10 during prime */
    irr_pc_step(&pc, &in, &out);
    in = base(PRIME_US + 1000);
    in.flow_pulses = 11;
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_UINT64(11, out.lifetime_pulses);
    TEST_ASSERT_EQUAL_UINT64(1, out.dose_pulses); /* dose restarts, lifetime does not */
}

static void test_normal_dose_closed_loop(void)
{
    irr_pc_config_t c = cfg();
    c.ul_per_pulse = 500;
    c.prime_us = 1500000;
    c.coast_us = 1000000;
    irr_pc_t pc;
    irr_pc_init(&pc, &c);
    irr_pc_reset(&pc, 0);

    irr::HydraulicSystem sys;
    sys.init(100.0, 0.5, 1.5, 1.0, 0.0005);
    sys.add_water(100.0); /* fill the tank to capacity */

    irr_pc_order_t o;
    o.valve_index = 0;
    o.volume_ul = 50000; /* 50 ml -> 100 pulses -> 0.05 L */
    o.deadline = 60000000;
    o.permit_expiry = 60000000;
    TEST_ASSERT_TRUE(irr_pc_start(&pc, &o, 0));

    const int64_t dt_us = 20000;
    const double dt = 0.02;
    uint64_t prev_pulses = 0;
    int32_t flow_val = 0;
    bool saw_pump_on = false;
    bool saw_valve_open = false;

    for (int i = 0; i < 3000; i++) {
        irr_pc_outputs_t out;
        irr_pc_inputs_t in = base((int64_t)i * dt_us);
        in.flow_pulses = sys.pulses();
        in.flow_lps = mk(flow_val, -3, IRR_QUALITY_VALID);
        in.tank_level = mk((int32_t)(sys.tank_volume() * 10.0), 0,
                           IRR_QUALITY_VALID);

        irr_pc_step(&pc, &in, &out);
        saw_pump_on = saw_pump_on || out.pump_on;
        saw_valve_open = saw_valve_open || out.valve_open;

        sys.set_pump(out.pump_on);
        sys.set_valve(out.valve_open);
        sys.step(dt);

        flow_val = (sys.pulses() > prev_pulses) ? 500 : 0;
        prev_pulses = sys.pulses();

        if (out.state == IRR_PC_STATE_STOPPED || out.state == IRR_PC_STATE_FAULT) {
            TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_STOPPED, out.state);
            TEST_ASSERT_TRUE(out.dose_complete);
            TEST_ASSERT_TRUE(out.stop_verified);
            break;
        }
    }

    TEST_ASSERT_TRUE(saw_pump_on);
    TEST_ASSERT_TRUE(saw_valve_open);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_STOPPED, pc.state);

    /* Modeled water effect: metered outflow never under-delivers and stays
     * within a bounded overshoot (one full-flow step), and the hydraulic path
     * conserves mass. */
    double expected_l = 50000.0 / 1e6; /* 0.05 L */
    TEST_ASSERT_TRUE(sys.total_outflow() >= expected_l);
    TEST_ASSERT_TRUE(sys.total_outflow() <= expected_l + 0.02);
    TEST_ASSERT_DOUBLE_WITHIN(1e-9, 0.0, sys.mass_balance_residual());
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_normal_bringup_completes);
    RUN_TEST(test_terminal_stop_fences_restart);
    RUN_TEST(test_renewal_at_expiry_rejected);
    RUN_TEST(test_reserve_pump_once_preserves_dose);
    RUN_TEST(test_both_pumps_failed_no_restart_loop);
    RUN_TEST(test_no_reserve_on_low_flow);
    RUN_TEST(test_empty_tank_inhibit);
    RUN_TEST(test_blockage);
    RUN_TEST(test_pressure_disagreement_and_exclusion);
    RUN_TEST(test_flow_sensor_fail_no_volume_claim);
    RUN_TEST(test_enclosure_wet);
    RUN_TEST(test_sustained_post_stop_flow_locks_out);
    RUN_TEST(test_stuck_open);
    RUN_TEST(test_stuck_closed);
    RUN_TEST(test_infeasible_dose_rejected);
    RUN_TEST(test_standalone_isolation_lockout);
    RUN_TEST(test_lifetime_meter_never_resets);
    RUN_TEST(test_normal_dose_closed_loop);
    return UNITY_END();
}
