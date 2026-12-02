// Requirements: PC-T-004, PC-T-005
#include "unity.h"

#include <cmath>

extern "C" {
#include "controllers/pc/pc_controller.h"
#include "controllers/pc/pc_target_inputs.h"
#include "controllers/pc/pc_node.h"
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

static void test_relative_renewal_clamps_to_run_deadline(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    irr_pc_reset(&pc, 0);

    irr_pc_order_t o;
    o.valve_index = 0;
    o.volume_ul = 100000;
    o.deadline = 30000000;    /* original local run deadline: 30 s */
    o.permit_expiry = 5000000; /* initial permit: 5 s */
    TEST_ASSERT_TRUE(irr_pc_start_op(&pc, &o, 42u, 0));

    /* A relative renewal may not extend the run past its original deadline. */
    TEST_ASSERT_TRUE(irr_pc_renew_op(&pc, 42u, 1u, 100000000, 1000000));
    TEST_ASSERT_EQUAL_INT64(30000000, pc.order.permit_expiry);

    /* A shorter fresh renewal cannot shorten an accepted expiry. */
    TEST_ASSERT_TRUE(irr_pc_renew_op(&pc, 42u, 2u, 2000000, 2000000));
    TEST_ASSERT_EQUAL_INT64(30000000, pc.order.permit_expiry);

    /* Stale/mismatched operation IDs never touch the active permit. */
    TEST_ASSERT_FALSE(irr_pc_renew_op(&pc, 41u, 3u, 10000000, 3000000));
    TEST_ASSERT_EQUAL_INT64(30000000, pc.order.permit_expiry);

    /* Operation-scoped stop: a stale ID must not stop the newer operation. */
    TEST_ASSERT_FALSE(irr_pc_stop_op(&pc, 41u, 4000000));
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_PRIMING, pc.state);
    TEST_ASSERT_TRUE(irr_pc_stop_op(&pc, 42u, 4000000));
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_COASTING, pc.state);
}

static void test_relative_renewal_from_unrelated_clock_origin(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    irr_pc_reset(&pc, 0);

    const irr_time_us origin = 7000000000000LL; /* unrelated node boot epoch */
    irr_pc_order_t o;
    o.valve_index = 0;
    o.volume_ul = 100000;
    o.deadline = origin + 30000000;
    o.permit_expiry = origin + 5000000;
    TEST_ASSERT_TRUE(irr_pc_start_op(&pc, &o, 7u, origin));

    /* The duration is measured from this node's receipt time, not shared
     * wall-clock microseconds from the master. */
    TEST_ASSERT_TRUE(irr_pc_renew_op(&pc, 7u, 1u, 10000000,
                                     origin + 1000000));
    TEST_ASSERT_EQUAL_INT64(origin + 11000000, pc.order.permit_expiry);
}

static void test_duplicate_and_stale_renewal_sequences_are_fenced(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    irr_pc_reset(&pc, 0);

    irr_pc_order_t o;
    o.valve_index = 0;
    o.volume_ul = 100000;
    o.deadline = 30000000;    /* 30 s */
    o.permit_expiry = 5000000; /* 5 s */
    TEST_ASSERT_TRUE(irr_pc_start_op(&pc, &o, 42u, 0));

    /* Fresh renewal: accepted relative to local receipt. */
    TEST_ASSERT_TRUE(irr_pc_renew_op(&pc, 42u, 1u, 10000000, 1000000));
    const irr_time_us accepted = 11000000;
    TEST_ASSERT_EQUAL_INT64(accepted, pc.order.permit_expiry);

    /* Delayed retransmission of the same transaction must not extend it. */
    TEST_ASSERT_TRUE(irr_pc_renew_op(&pc, 42u, 1u, 10000000, 2000000));
    TEST_ASSERT_EQUAL_INT64(accepted, pc.order.permit_expiry);

    /* An older sequence is stale and cannot change the permit. */
    TEST_ASSERT_FALSE(irr_pc_renew_op(&pc, 42u, 0u, 10000000, 3000000));
    TEST_ASSERT_EQUAL_INT64(accepted, pc.order.permit_expiry);

    /* A genuinely new transaction still extends the permit. */
    TEST_ASSERT_TRUE(irr_pc_renew_op(&pc, 42u, 2u, 10000000, 3000000));
    TEST_ASSERT_EQUAL_INT64(13000000, pc.order.permit_expiry);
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

static void test_valve_index_validated_and_reported(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    irr_pc_reset(&pc, 0);

    /* Out-of-range outlet must be rejected, never aliased to outlet 0 (F10). */
    irr_pc_order_t o;
    o.valve_index = IRR_PC_VALVE_COUNT; /* 4: invalid */
    o.volume_ul = 5000;
    o.deadline = 100000000;
    o.permit_expiry = 100000000;
    TEST_ASSERT_FALSE(irr_pc_start(&pc, &o, 0));

    /* A valid outlet is reported back so the actuator drives it specifically. */
    o.valve_index = 2;
    TEST_ASSERT_TRUE(irr_pc_start(&pc, &o, 0));
    irr_pc_outputs_t out;
    irr_pc_inputs_t in = base(PRIME_US);
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_UINT8(2, out.valve_index);
}

static void complete_clean_dose(irr_pc_t *pc, irr_pc_order_t *o,
                                irr_operation_id_t id)
{
    const uint64_t base_pulses = pc->lifetime_pulses;

    TEST_ASSERT_TRUE(irr_pc_start_op(pc, o, id, 0));
    irr_pc_outputs_t out;
    irr_pc_inputs_t in;
    advance_prime(pc, &out);
    for (int i = 0; i < 10; i++) {
        in = base(PRIME_US + (i + 1) * 1000);
        in.flow_pulses = base_pulses + (uint64_t)(i + 1);
        irr_pc_step(pc, &in, &out);
    }
    in = base(PRIME_US + 10 * 1000 + COAST_US);
    in.flow_pulses = base_pulses + 10u;
    in.flow_lps = mk(0, -3, IRR_QUALITY_VALID);
    irr_pc_step(pc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_STOPPED, pc->state);
    TEST_ASSERT_TRUE(pc->dose_complete);
    TEST_ASSERT_TRUE(pc->stop_verified);
}

static void test_operation_id_idempotent_replay(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    irr_pc_reset(&pc, 0);

    irr_pc_order_t o;
    o.valve_index = 0;
    o.volume_ul = 5000;
    o.deadline = 100000000;
    o.permit_expiry = 100000000;

    TEST_ASSERT_TRUE(irr_pc_start_op(&pc, &o, 1u, 0));
    irr_pc_outputs_t out;
    advance_prime(&pc, &out);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_DELIVERING, out.state);

    /* A replayed START of the active operation is idempotent: accepted without
     * resetting the meter or expiry (F02). */
    TEST_ASSERT_TRUE(irr_pc_start_op(&pc, &o, 1u, PRIME_US + 1000));
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_DELIVERING, pc.state);

    /* A different operation while active is rejected (F02). */
    TEST_ASSERT_FALSE(irr_pc_start_op(&pc, &o, 2u, PRIME_US + 1000));
}

static void test_operation_fencing_rearm(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    irr_pc_reset(&pc, 0);

    irr_pc_order_t o;
    o.valve_index = 0;
    o.volume_ul = 5000;
    o.deadline = 100000000;
    o.permit_expiry = 100000000;

    complete_clean_dose(&pc, &o, 1u);

    /* A replay of the completed operation stays fenced (F28). */
    TEST_ASSERT_FALSE(irr_pc_start_op(&pc, &o, 1u, COAST_US + 1));

    /* A distinct newer operation re-arms without a blanket reset (F28). */
    TEST_ASSERT_TRUE(irr_pc_start_op(&pc, &o, 2u, COAST_US + 1));
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_PRIMING, pc.state);
}

static void test_prior_operation_replay_fenced_after_newer_admission(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    irr_pc_reset(&pc, 0);

    irr_pc_order_t o;
    o.valve_index = 0;
    o.volume_ul = 5000;
    o.deadline = 100000000;
    o.permit_expiry = 100000000;

    const irr_time_us t = 5000000;
    complete_clean_dose(&pc, &o, 1u);
    complete_clean_dose(&pc, &o, 2u);

    /* Operations 1 and 2 completed cleanly. A delayed replay of either is
     * stale once the newer ID has been admitted (F28). */
    TEST_ASSERT_FALSE(irr_pc_start_op(&pc, &o, 1u, t));
    TEST_ASSERT_FALSE(irr_pc_start_op(&pc, &o, 2u, t));

    /* A strictly newer ID re-arms normally. */
    TEST_ASSERT_TRUE(irr_pc_start_op(&pc, &o, 3u, t));
    const irr_time_us accepted_permit = pc.order.permit_expiry;
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_PRIMING, pc.state);

    /* Its duplicate is idempotent and cannot reset the accepted expiry. */
    TEST_ASSERT_TRUE(irr_pc_start_op(&pc, &o, 3u, t + 1000));
    TEST_ASSERT_EQUAL_INT64(accepted_permit, pc.order.permit_expiry);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_PRIMING, pc.state);

    /* A newer ID cannot overlap the still-active operation. */
    TEST_ASSERT_FALSE(irr_pc_start_op(&pc, &o, 4u, t + 1000));

    /* A local re-arm cannot cancel live actuation. */
    TEST_ASSERT_FALSE(irr_pc_reset(&pc, t + 2000));
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_PRIMING, pc.state);

    /* Stop cleanly (verified cessation of flow) so the terminal fence can be
     * re-armed without inventing target completion. */
    TEST_ASSERT_TRUE(irr_pc_stop_op(&pc, 3u, t + 2000));
    irr_pc_inputs_t in = base(t + 2000 + COAST_US);
    in.flow_pulses = pc.flow_pulses_prev;
    in.flow_lps = mk(0, -3, IRR_QUALITY_VALID);
    irr_pc_outputs_t out;
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_STOPPED, pc.state);
    TEST_ASSERT_TRUE(pc.stop_verified);
    TEST_ASSERT_FALSE(pc.dose_complete);
    TEST_ASSERT_TRUE(irr_pc_reset(&pc, t + 3000));

    /* A local output re-arm is not a new power session: stale IDs remain
     * fenced until a strictly newer ID is admitted. */
    TEST_ASSERT_FALSE(irr_pc_start_op(&pc, &o, 1u, t + 3000));
    TEST_ASSERT_FALSE(irr_pc_start_op(&pc, &o, 2u, t + 3000));
    TEST_ASSERT_FALSE(irr_pc_start_op(&pc, &o, 3u, t + 3000));
    TEST_ASSERT_TRUE(irr_pc_start_op(&pc, &o, 4u, t + 3000));
}

static void test_operation_id_invalid_and_wrap_fenced(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    irr_pc_reset(&pc, 0);

    irr_pc_order_t o;
    o.valve_index = 0;
    o.volume_ul = 5000;
    o.deadline = 100000000;
    o.permit_expiry = 100000000;

    const irr_time_us t = 5000000;
    complete_clean_dose(&pc, &o, 1u);

    /* The reserved ID 0 is not an identified operation and cannot revive a
     * terminal operation. */
    TEST_ASSERT_FALSE(irr_pc_start_op(&pc, &o, IRR_OPERATION_ID_NONE, t));

    irr_pc_reset(&pc, t + 1000);
    /* After an identified admission, the legacy/unidentified path cannot be
     * used to bypass the admission high-water mark. */
    TEST_ASSERT_FALSE(irr_pc_start_op(&pc, &o, IRR_OPERATION_ID_NONE, t + 2000));

    /* Admit the highest 64-bit ID, then prove that a wrapped low ID is treated
     * as non-increasing stale work, not as a fresh operation. An active
     * operation cannot be re-armed away by reset. */
    TEST_ASSERT_TRUE(irr_pc_start_op(&pc, &o, UINT64_MAX, t + 2000));
    TEST_ASSERT_FALSE(irr_pc_reset(&pc, t + 2500));
    TEST_ASSERT_TRUE(irr_pc_stop_op(&pc, UINT64_MAX, t + 2500));
    irr_pc_inputs_t in = base(t + 2500 + COAST_US);
    in.flow_pulses = pc.flow_pulses_prev;
    in.flow_lps = mk(0, -3, IRR_QUALITY_VALID);
    irr_pc_outputs_t out;
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_STOPPED, pc.state);
    TEST_ASSERT_TRUE(pc.stop_verified);
    TEST_ASSERT_TRUE(irr_pc_reset(&pc, t + 3000));
    TEST_ASSERT_FALSE(irr_pc_start_op(&pc, &o, 1u, t + 4000));
    TEST_ASSERT_FALSE(irr_pc_start_op(&pc, &o, UINT64_MAX, t + 4000));
}


static void test_measured_dose_reports_explicit_validity(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    irr_pc_reset(&pc, 0);

    uint64_t dose = 0;
    TEST_ASSERT_EQUAL_INT(IRR_VALIDITY_UNKNOWN,
                          (int)irr_pc_measured_dose(&pc, &dose));
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN, dose);

    irr_pc_order_t o;
    o.valve_index = 0;
    o.volume_ul = 5000;
    o.deadline = 100000000;
    o.permit_expiry = 100000000;
    TEST_ASSERT_TRUE(irr_pc_start_op(&pc, &o, 7u, 0));

    irr_pc_outputs_t out;
    irr_pc_inputs_t in;
    advance_prime(&pc, &out);
    TEST_ASSERT_EQUAL_INT(IRR_VALIDITY_VALID,
                          (int)irr_pc_measured_dose(&pc, &dose));
    TEST_ASSERT_EQUAL_UINT64(0u, dose);

    in = base(PRIME_US + 1000);
    in.flow_pulses = 4;
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_VALIDITY_VALID,
                          (int)irr_pc_measured_dose(&pc, &dose));
    TEST_ASSERT_EQUAL_UINT64(2000u, dose);

    /* The flow path is no longer qualified: never expose the partial total as
     * a valid measurement, and use the unknown sentinel instead of zero. */
    in = base(PRIME_US + 2000);
    in.flow_pulses = 4;
    in.flow_sensor_ok = false;
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_VALIDITY_INVALID,
                          (int)irr_pc_measured_dose(&pc, &dose));
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN, dose);

    /* A later healthy sample cannot restore validity for the faulted
     * operation once its result has been latched. */
    in = base(PRIME_US + 3000);
    in.flow_pulses = 4;
    in.flow_sensor_ok = true;
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_VALIDITY_INVALID,
                          (int)irr_pc_measured_dose(&pc, &dose));
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN, dose);

    /* A re-arm preserves the latched (invalid) terminal measurement as
     * evidence instead of silently clearing it to a fresh unknown. */
    TEST_ASSERT_TRUE(irr_pc_reset(&pc, PRIME_US + 4000));
    TEST_ASSERT_EQUAL_INT(IRR_VALIDITY_INVALID,
                          (int)irr_pc_measured_dose(&pc, &dose));
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN, dose);

    /* The next operation clears the terminal evidence. */
    TEST_ASSERT_TRUE(irr_pc_start_op(&pc, &o, 8u, PRIME_US + 5000));
    TEST_ASSERT_EQUAL_INT(IRR_VALIDITY_UNKNOWN,
                          (int)irr_pc_measured_dose(&pc, &dose));
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN, dose);
}

static void test_measured_dose_retained_after_clean_terminal(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    irr_pc_reset(&pc, 0);

    irr_pc_order_t o;
    o.valve_index = 0;
    o.volume_ul = 5000;
    o.deadline = 100000000;
    o.permit_expiry = 100000000;
    complete_clean_dose(&pc, &o, 9u);

    uint64_t dose = 0;
    TEST_ASSERT_EQUAL_INT(IRR_VALIDITY_VALID,
                          (int)irr_pc_measured_dose(&pc, &dose));
    TEST_ASSERT_EQUAL_UINT64(5000u, dose);

    /* Post-terminal flow samples cannot invalidate the latched result. */
    irr_pc_outputs_t out;
    irr_pc_inputs_t in = base(PRIME_US + 100 * 1000);
    in.flow_pulses = 10;
    in.flow_sensor_ok = false;
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_VALIDITY_VALID,
                          (int)irr_pc_measured_dose(&pc, &dose));
    TEST_ASSERT_EQUAL_UINT64(5000u, dose);

    /* A new operation starts with no carried validity. */
    TEST_ASSERT_TRUE(irr_pc_start_op(&pc, &o, 10u, 5000000));
    TEST_ASSERT_EQUAL_INT(IRR_VALIDITY_UNKNOWN,
                          (int)irr_pc_measured_dose(&pc, &dose));
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN, dose);

    in = base(5001000);
    in.flow_pulses = 10;
    in.flow_sensor_ok = true;
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_VALIDITY_VALID,
                          (int)irr_pc_measured_dose(&pc, &dose));
    TEST_ASSERT_EQUAL_UINT64(0u, dose);

    in = base(5002000);
    in.flow_pulses = 10;
    in.flow_sensor_ok = false;
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_VALIDITY_INVALID,
                          (int)irr_pc_measured_dose(&pc, &dose));
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN, dose);
}

static void test_idle_stop_does_not_fabricate_unverified_terminal(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    TEST_ASSERT_TRUE(irr_pc_reset(&pc, 0));

    /* No active order: STOP is a no-op, not an unverified terminal state. */
    irr_pc_stop(&pc, 0);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_IDLE, pc.state);
    TEST_ASSERT_FALSE(pc.stop_verified);
    TEST_ASSERT_TRUE(irr_pc_reset(&pc, 0));
}

static void test_reset_refuses_active_watering(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    TEST_ASSERT_TRUE(irr_pc_reset(&pc, 0));

    irr_pc_order_t o;
    o.valve_index = 0;
    o.volume_ul = 100000;
    o.deadline = 100000000;
    o.permit_expiry = 100000000;
    TEST_ASSERT_TRUE(irr_pc_start_op(&pc, &o, 11u, 0));

    irr_pc_outputs_t out;
    advance_prime(&pc, &out);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_DELIVERING, out.state);

    /* A blanket re-arm must not cancel live watering. */
    TEST_ASSERT_FALSE(irr_pc_reset(&pc, PRIME_US + 1000));
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_DELIVERING, pc.state);
    TEST_ASSERT_TRUE(pc.order_active);
    TEST_ASSERT_EQUAL_UINT64(11u, pc.active_operation_id);

    /* Actuation continues; the rejected reset did not disturb any output. */
    irr_pc_inputs_t in = base(PRIME_US + 2000);
    in.flow_pulses = 1;
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_DELIVERING, out.state);
    TEST_ASSERT_TRUE(out.pump_on);
    TEST_ASSERT_TRUE(out.valve_open);
}

static void test_reset_refuses_leak_resource_lockout(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    TEST_ASSERT_TRUE(irr_pc_reset(&pc, 0));

    irr_pc_order_t o;
    o.valve_index = 0;
    o.volume_ul = 5000;
    o.deadline = 100000000;
    o.permit_expiry = 100000000;
    TEST_ASSERT_TRUE(irr_pc_start_op(&pc, &o, 21u, 0));

    irr_pc_outputs_t out;
    irr_pc_inputs_t in;
    advance_prime(&pc, &out);
    for (int i = 0; i < 10; i++) {
        in = base(PRIME_US + (i + 1) * 1000);
        in.flow_pulses = (uint64_t)(i + 1);
        irr_pc_step(&pc, &in, &out);
    }
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_COASTING, out.state);

    /* Sustained post-stop flow latches LEAK + resource lockout. */
    in = base(PRIME_US + 10 * 1000 + COAST_US);
    in.flow_pulses = 10;
    in.flow_lps = mk(500, -3, IRR_QUALITY_VALID);
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_PC_FAULT_LEAK, out.fault);
    TEST_ASSERT_TRUE(out.resource_locked);
    TEST_ASSERT_TRUE(pc.resource_locked);

    /* No hardware evidence reaches this API, so the lockout must survive. */
    TEST_ASSERT_FALSE(irr_pc_reset(&pc, PRIME_US + 20000));
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_FAULT, pc.state);
    TEST_ASSERT_EQUAL_INT(IRR_PC_FAULT_LEAK, pc.fault);
    TEST_ASSERT_TRUE(pc.resource_locked);

    /* A later unrelated fault must not launder the leak lockout into a
     * clearable ordinary fault. */
    in = base(PRIME_US + 20000);
    in.flow_pulses = 10;
    in.enclosure_wet = true;
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_PC_FAULT_WET, out.fault);
    TEST_ASSERT_TRUE(out.resource_locked);
    TEST_ASSERT_FALSE(irr_pc_reset(&pc, PRIME_US + 25000));

    /* It stays latched across later evaluations too. */
    in = base(PRIME_US + 30000);
    in.flow_pulses = 10;
    in.flow_lps = mk(0, -3, IRR_QUALITY_VALID);
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_FAULT, out.state);
    TEST_ASSERT_TRUE(out.resource_locked);
}

static void test_reset_refuses_isolation_manual_intervention(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    TEST_ASSERT_TRUE(irr_pc_reset(&pc, 0));

    irr_pc_order_t o;
    o.valve_index = 0;
    o.volume_ul = 100000;
    o.deadline = 100000000;
    o.permit_expiry = 100000000;
    TEST_ASSERT_TRUE(irr_pc_start_op(&pc, &o, 22u, 0));

    irr_pc_outputs_t out;
    irr_pc_inputs_t in = base(0);
    in.standalone_mode = true;
    in.isolation_available = false;
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_PC_FAULT_ISOLATION, out.fault);
    TEST_ASSERT_TRUE(out.needs_manual_intervention);
    TEST_ASSERT_TRUE(pc.needs_manual_intervention);

    TEST_ASSERT_FALSE(irr_pc_reset(&pc, 1000));
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_FAULT, pc.state);
    TEST_ASSERT_TRUE(pc.needs_manual_intervention);

    /* Isolation becoming available again does not retroactively clear the
     * lockout; that requires explicit service evidence/boot. */
    in = base(2000);
    in.isolation_available = true;
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_FAULT, out.state);
    TEST_ASSERT_TRUE(out.needs_manual_intervention);
}

static void test_reset_refuses_unverified_stop(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    TEST_ASSERT_TRUE(irr_pc_reset(&pc, 0));

    irr_pc_order_t o;
    o.valve_index = 0;
    o.volume_ul = 100000;
    o.deadline = 100000000;
    o.permit_expiry = 10000;
    TEST_ASSERT_TRUE(irr_pc_start_op(&pc, &o, 31u, 0));

    /* Permit expiry stops the order without proof that flow ceased. */
    irr_pc_outputs_t out;
    irr_pc_inputs_t in = base(10000);
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_STOPPED, out.state);
    TEST_ASSERT_FALSE(pc.stop_verified);

    TEST_ASSERT_FALSE(irr_pc_reset(&pc, 10001));
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_STOPPED, pc.state);
    TEST_ASSERT_FALSE(pc.stop_verified);

    /* The terminal fence also rejects a newer operation until boot/recovery. */
    TEST_ASSERT_FALSE(irr_pc_start_op(&pc, &o, 32u, 10002));
}

static void test_clean_reset_preserves_high_water_and_measurement(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    TEST_ASSERT_TRUE(irr_pc_reset(&pc, 0));

    irr_pc_order_t o;
    o.valve_index = 0;
    o.volume_ul = 5000;
    o.deadline = 100000000;
    o.permit_expiry = 100000000;
    complete_clean_dose(&pc, &o, 41u);

    uint64_t dose = 0;
    TEST_ASSERT_EQUAL_INT(IRR_VALIDITY_VALID,
                          (int)irr_pc_measured_dose(&pc, &dose));
    TEST_ASSERT_EQUAL_UINT64(5000u, dose);

    TEST_ASSERT_TRUE(irr_pc_reset(&pc, PRIME_US + 20000));
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_IDLE, pc.state);
    TEST_ASSERT_FALSE(pc.order_active);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_ID_NONE, pc.active_operation_id);
    TEST_ASSERT_EQUAL_UINT64(41u, pc.last_operation_id);

    /* Terminal measurement is retained until the next START. */
    TEST_ASSERT_EQUAL_INT(IRR_VALIDITY_VALID,
                          (int)irr_pc_measured_dose(&pc, &dose));
    TEST_ASSERT_EQUAL_UINT64(5000u, dose);

    /* A replay of the completed operation remains fenced after re-arm. */
    TEST_ASSERT_FALSE(irr_pc_start_op(&pc, &o, 41u, PRIME_US + 21000));

    /* The next distinct operation starts cleanly and replaces the evidence. */
    TEST_ASSERT_TRUE(irr_pc_start_op(&pc, &o, 42u, PRIME_US + 21000));
    TEST_ASSERT_EQUAL_INT(IRR_VALIDITY_UNKNOWN,
                          (int)irr_pc_measured_dose(&pc, &dose));
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN, dose);
}

static void test_coast_invalid_flow_never_verifies_stop(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    TEST_ASSERT_TRUE(irr_pc_reset(&pc, 0));

    irr_pc_order_t o;
    o.valve_index = 0;
    o.volume_ul = 5000;
    o.deadline = 100000000;
    o.permit_expiry = 100000000;
    TEST_ASSERT_TRUE(irr_pc_start_op(&pc, &o, 61u, 0));

    irr_pc_outputs_t out;
    irr_pc_inputs_t in;
    advance_prime(&pc, &out);
    for (int i = 0; i < 10; i++) {
        in = base(PRIME_US + (i + 1) * 1000);
        in.flow_pulses = (uint64_t)(i + 1);
        irr_pc_step(&pc, &in, &out);
    }
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_COASTING, out.state);

    /* Invalid flow telemetry cannot prove cessation: fail closed. */
    in = base(PRIME_US + 10 * 1000 + COAST_US);
    in.flow_pulses = 10;
    in.flow_lps = mk(0, -3, IRR_QUALITY_INVALID);
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_STOPPED, out.state);
    TEST_ASSERT_FALSE(out.stop_verified);
    TEST_ASSERT_FALSE(out.dose_complete);
    TEST_ASSERT_FALSE(pc.stop_verified);
    TEST_ASSERT_FALSE(pc.dose_complete);

    /* The unverified terminal stop remains fenced. */
    TEST_ASSERT_FALSE(irr_pc_reset(&pc, PRIME_US + 20000));
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_STOPPED, pc.state);
    TEST_ASSERT_FALSE(irr_pc_start_op(&pc, &o, 62u, PRIME_US + 20000));
}

static void test_coast_unsupported_flow_never_verifies_stop(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    TEST_ASSERT_TRUE(irr_pc_reset(&pc, 0));

    irr_pc_order_t o;
    o.valve_index = 0;
    o.volume_ul = 5000;
    o.deadline = 100000000;
    o.permit_expiry = 100000000;
    TEST_ASSERT_TRUE(irr_pc_start_op(&pc, &o, 63u, 0));

    irr_pc_outputs_t out;
    irr_pc_inputs_t in;
    advance_prime(&pc, &out);
    for (int i = 0; i < 10; i++) {
        in = base(PRIME_US + (i + 1) * 1000);
        in.flow_pulses = (uint64_t)(i + 1);
        irr_pc_step(&pc, &in, &out);
    }
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_COASTING, out.state);

    /* An unsupported flow channel also cannot prove cessation. */
    in = base(PRIME_US + 10 * 1000 + COAST_US);
    in.flow_pulses = 10;
    in.flow_lps = mk(0, -3, IRR_QUALITY_UNSUPPORTED);
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_STOPPED, out.state);
    TEST_ASSERT_FALSE(out.stop_verified);
    TEST_ASSERT_FALSE(out.dose_complete);
    TEST_ASSERT_FALSE(pc.stop_verified);
    TEST_ASSERT_FALSE(pc.dose_complete);

    TEST_ASSERT_FALSE(irr_pc_reset(&pc, PRIME_US + 20000));
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_STOPPED, pc.state);
    TEST_ASSERT_FALSE(irr_pc_start_op(&pc, &o, 64u, PRIME_US + 20000));
}

static void test_reset_refuses_wet_hazard(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    TEST_ASSERT_TRUE(irr_pc_reset(&pc, 0));

    irr_pc_outputs_t out;
    irr_pc_inputs_t in = base(0);
    in.enclosure_wet = true;
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_PC_FAULT_WET, out.fault);
    TEST_ASSERT_TRUE(pc.hazard_latched);

    /* Wet enclosure is a physical hazard: no evidence reaches reset. */
    TEST_ASSERT_FALSE(irr_pc_reset(&pc, 1000));
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_FAULT, pc.state);
    TEST_ASSERT_EQUAL_INT(IRR_PC_FAULT_WET, pc.fault);

    /* A later unrelated fault must not launder the sticky hazard. */
    in = base(2000);
    in.pressure_out_pa = mk(250000, 0, IRR_QUALITY_VALID);
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_PC_FAULT_PRESSURE, out.fault);
    TEST_ASSERT_TRUE(pc.hazard_latched);
    TEST_ASSERT_FALSE(irr_pc_reset(&pc, 3000));
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_FAULT, pc.state);
}

static void test_reset_refuses_stuck_open_hazard(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    TEST_ASSERT_TRUE(irr_pc_reset(&pc, 0));

    irr_pc_order_t o;
    o.valve_index = 0;
    o.volume_ul = 5000;
    o.deadline = 100000000;
    o.permit_expiry = 100000000;
    TEST_ASSERT_TRUE(irr_pc_start_op(&pc, &o, 65u, 0));

    irr_pc_outputs_t out;
    irr_pc_inputs_t in;
    advance_prime(&pc, &out);
    for (int i = 0; i < 10; i++) {
        in = base(PRIME_US + (i + 1) * 1000);
        in.flow_pulses = (uint64_t)(i + 1);
        irr_pc_step(&pc, &in, &out);
    }
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_COASTING, out.state);

    in = base(PRIME_US + 10 * 1000 + 1000);
    in.flow_pulses = 10;
    in.vc_open = true;
    in.flow_lps = mk(500, -3, IRR_QUALITY_VALID);
    irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_PC_FAULT_STUCK_OPEN, out.fault);
    TEST_ASSERT_TRUE(pc.hazard_latched);

    TEST_ASSERT_FALSE(irr_pc_reset(&pc, PRIME_US + 20000));
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_FAULT, pc.state);
    TEST_ASSERT_EQUAL_INT(IRR_PC_FAULT_STUCK_OPEN, pc.fault);
}

static void test_start_rejects_lockouts_in_any_state(void)
{
    irr_pc_t pc;
    irr_pc_init(&pc, NULL);
    TEST_ASSERT_TRUE(irr_pc_reset(&pc, 0));

    irr_pc_order_t o;
    o.valve_index = 0;
    o.volume_ul = 5000;
    o.deadline = 100000000;
    o.permit_expiry = 100000000;

    /* White-box: force each lockout while the visible state is IDLE. */
    pc.resource_locked = true;
    TEST_ASSERT_FALSE(irr_pc_start_op(&pc, &o, 71u, 0));
    pc.resource_locked = false;

    pc.needs_manual_intervention = true;
    TEST_ASSERT_FALSE(irr_pc_start_op(&pc, &o, 71u, 0));
    pc.needs_manual_intervention = false;

    pc.hazard_latched = true;
    TEST_ASSERT_FALSE(irr_pc_start_op(&pc, &o, 71u, 0));
    pc.hazard_latched = false;

    TEST_ASSERT_TRUE(irr_pc_start_op(&pc, &o, 71u, 0));
}

static void test_uncommissioned_calibration_rejects_start_and_renew(void)
{
    irr_pc_t pc;
    irr_pc_config_t config = cfg();
    config.ul_per_pulse = 0;
    irr_pc_init(&pc, &config);
    irr_pc_order_t order = {0, 5000, 100000000, 100000000};
    TEST_ASSERT_FALSE(irr_pc_start(&pc, &order, 0));
    TEST_ASSERT_FALSE(irr_pc_start_op(&pc, &order, 1, 0));
    TEST_ASSERT_FALSE(pc.order_active);
    TEST_ASSERT_EQUAL_UINT64(0, pc.last_operation_id);

    irr_pc_init(&pc, nullptr);
    TEST_ASSERT_TRUE(irr_pc_start_op(&pc, &order, 1, 0));
    pc.cfg.ul_per_pulse = 0; /* Lost calibration cannot extend authority. */
    TEST_ASSERT_FALSE(irr_pc_renew_op(&pc, 1, 1, 1000000, 1000));
    TEST_ASSERT_FALSE(pc.renewal_seq_seen);
    TEST_ASSERT_EQUAL_INT64(order.permit_expiry, pc.order.permit_expiry);
}

static void test_target_missing_drivers_never_claim_valid_or_isolated(void)
{
    irr_pc_inputs_t in;
    irr_pc_target_fill_inputs(&in, 987654321);
    const irr_telemetry_t *channels[] = {
        &in.pressure_in_pa, &in.pressure_out_pa, &in.tank_level,
        &in.flow_lps, &in.main_pump_current_ma, &in.reserve_pump_current_ma
    };
    for (const auto *channel : channels) {
        TEST_ASSERT_EQUAL_INT(IRR_QUALITY_UNSUPPORTED, channel->quality);
        TEST_ASSERT_EQUAL_INT64(0, channel->timestamp_us);
    }
    TEST_ASSERT_EQUAL_INT64(987654321, in.now_us);
    TEST_ASSERT_FALSE(in.flow_sensor_ok);
    TEST_ASSERT_FALSE(in.isolation_available);
    TEST_ASSERT_FALSE(in.isolation_verified);
    TEST_ASSERT_EQUAL_INT(0, in.tank_level.value);

    irr_pc_config_t config = cfg();
    config.ul_per_pulse = 0;
    irr_pc_t pc;
    irr_pc_init(&pc, &config);
    irr_pc_outputs_t output;
    irr_pc_step(&pc, &in, &output);
    TEST_ASSERT_FALSE(output.pump_on);
    TEST_ASSERT_FALSE(output.valve_open);
    TEST_ASSERT_FALSE(output.stop_verified);
    uint64_t dose = 0;
    TEST_ASSERT_NOT_EQUAL(IRR_VALIDITY_VALID, irr_pc_measured_dose(&pc, &dose));

    irr_pc_node_ctx_t node = {};
    irr_pc_node_init(&node, &pc, 0);
    irr_msg_t request = {}, response = {};
    request.type = IRR_MSG_TELEMETRY;
    TEST_ASSERT_TRUE(irr_pc_node_apply(&node, &request, &response, in.now_us));
    TEST_ASSERT_NOT_EQUAL(IRR_QUALITY_VALID, response.u.telemetry.quality);
    request.type = IRR_MSG_PC_STATUS;
    TEST_ASSERT_TRUE(irr_pc_node_apply(&node, &request, &response, in.now_us));
    TEST_ASSERT_NOT_EQUAL(IRR_VALIDITY_VALID, response.u.pc_status_ack.dose_validity);
    TEST_ASSERT_FALSE(response.u.pc_status_ack.dose_complete);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_uncommissioned_calibration_rejects_start_and_renew);
    RUN_TEST(test_target_missing_drivers_never_claim_valid_or_isolated);
    RUN_TEST(test_normal_bringup_completes);
    RUN_TEST(test_terminal_stop_fences_restart);
    RUN_TEST(test_renewal_at_expiry_rejected);
    RUN_TEST(test_relative_renewal_clamps_to_run_deadline);
    RUN_TEST(test_relative_renewal_from_unrelated_clock_origin);
    RUN_TEST(test_duplicate_and_stale_renewal_sequences_are_fenced);
    RUN_TEST(test_reserve_pump_once_preserves_dose);
    RUN_TEST(test_both_pumps_failed_no_restart_loop);
    RUN_TEST(test_no_reserve_on_low_flow);
    RUN_TEST(test_empty_tank_inhibit);
    RUN_TEST(test_blockage);
    RUN_TEST(test_pressure_disagreement_and_exclusion);
    RUN_TEST(test_flow_sensor_fail_no_volume_claim);
    RUN_TEST(test_measured_dose_reports_explicit_validity);
    RUN_TEST(test_measured_dose_retained_after_clean_terminal);
    RUN_TEST(test_enclosure_wet);
    RUN_TEST(test_sustained_post_stop_flow_locks_out);
    RUN_TEST(test_stuck_open);
    RUN_TEST(test_stuck_closed);
    RUN_TEST(test_infeasible_dose_rejected);
    RUN_TEST(test_standalone_isolation_lockout);
    RUN_TEST(test_lifetime_meter_never_resets);
    RUN_TEST(test_normal_dose_closed_loop);
    RUN_TEST(test_valve_index_validated_and_reported);
    RUN_TEST(test_operation_id_idempotent_replay);
    RUN_TEST(test_operation_fencing_rearm);
    RUN_TEST(test_prior_operation_replay_fenced_after_newer_admission);
    RUN_TEST(test_operation_id_invalid_and_wrap_fenced);
    RUN_TEST(test_idle_stop_does_not_fabricate_unverified_terminal);
    RUN_TEST(test_reset_refuses_active_watering);
    RUN_TEST(test_reset_refuses_leak_resource_lockout);
    RUN_TEST(test_reset_refuses_isolation_manual_intervention);
    RUN_TEST(test_reset_refuses_unverified_stop);
    RUN_TEST(test_clean_reset_preserves_high_water_and_measurement);
    RUN_TEST(test_coast_invalid_flow_never_verifies_stop);
    RUN_TEST(test_coast_unsupported_flow_never_verifies_stop);
    RUN_TEST(test_reset_refuses_wet_hazard);
    RUN_TEST(test_reset_refuses_stuck_open_hazard);
    RUN_TEST(test_start_rejects_lockouts_in_any_state);
    return UNITY_END();
}
