// Requirements: VC-T-001, VC-T-002
#include "unity.h"

#include <string.h>

#include "controllers/vc/vc_controller.h"

void setUp(void) {}
void tearDown(void) {}

static irr_vc_inputs_t good(int64_t now)
{
    irr_vc_inputs_t in;
    memset(&in, 0, sizeof(in));
    in.feedback_supported = true;
    in.open_feedback = false;
    in.closed_feedback = true;
    in.coil_current_ma.value = 500;
    in.coil_current_ma.scale = 0;
    in.coil_current_ma.quality = IRR_QUALITY_VALID;
    in.coil_ok = true;
    in.supply_mv.value = 12000;
    in.supply_mv.scale = 0;
    in.supply_mv.quality = IRR_QUALITY_VALID;
    in.supply_ok = true;
    in.now_us = now;
    return in;
}

static void test_valve_off_at_boot(void)
{
    irr_vc_t vc;
    irr_vc_init(&vc, NULL);
    irr_vc_outputs_t out;
    irr_vc_inputs_t in = good(0);

    /* Before boot: OFF, de-energized. */
    irr_vc_step(&vc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_VC_STATE_OFF, out.state);
    TEST_ASSERT_FALSE(out.valve_energized);
    TEST_ASSERT_FALSE(out.valve_open);

    /* After boot: IDLE, valve still de-energized. */
    irr_vc_boot(&vc, 5, 1);
    irr_vc_step(&vc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_VC_STATE_IDLE, out.state);
    TEST_ASSERT_FALSE(out.valve_energized);
}

static void test_addressed_open(void)
{
    irr_vc_t vc;
    irr_vc_init(&vc, NULL);
    irr_vc_boot(&vc, 5, 0);

    /* Wrong address is ignored. */
    TEST_ASSERT_FALSE(irr_vc_command(&vc, 4, IRR_VC_CMD_OPEN, 1000000, 0));

    /* Correct address opens. */
    TEST_ASSERT_TRUE(irr_vc_command(&vc, 5, IRR_VC_CMD_OPEN, 1000000, 0));

    irr_vc_outputs_t out;
    irr_vc_inputs_t in = good(0);
    irr_vc_step(&vc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_VC_STATE_OPENING, out.state);
    TEST_ASSERT_TRUE(out.valve_energized);
    TEST_ASSERT_TRUE(out.valve_open);
}

static void test_lease_expiry_deenergizes(void)
{
    irr_vc_t vc;
    irr_vc_init(&vc, NULL);
    irr_vc_boot(&vc, 1, 0);

    irr_vc_command(&vc, 1, IRR_VC_CMD_OPEN, 1000000, 0);

    irr_vc_outputs_t out;
    irr_vc_inputs_t in = good(0);
    in.open_feedback = true;
    in.closed_feedback = false;
    irr_vc_step(&vc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_VC_STATE_OPEN, out.state);

    /* At lease expiry the valve de-energizes (feedback present -> CLOSING). */
    in = good(1000000);
    in.open_feedback = true;
    in.closed_feedback = false;
    irr_vc_step(&vc, &in, &out);
    TEST_ASSERT_FALSE(out.valve_energized);
    TEST_ASSERT_FALSE(out.lease_active);
}

static void test_stale_renewal_rejected(void)
{
    irr_vc_t vc;
    irr_vc_init(&vc, NULL);
    irr_vc_boot(&vc, 1, 0);

    irr_vc_command(&vc, 1, IRR_VC_CMD_OPEN, 1000, 0);
    /* Renewal exactly at expiry is stale: rejected, no reactivation. */
    TEST_ASSERT_FALSE(irr_vc_command(&vc, 1, IRR_VC_CMD_RENEW, 1000, 1000));

    irr_vc_outputs_t out;
    irr_vc_inputs_t in = good(1000);
    in.open_feedback = true;
    in.closed_feedback = false;
    irr_vc_step(&vc, &in, &out);
    TEST_ASSERT_FALSE(out.valve_energized);
    TEST_ASSERT_FALSE(out.lease_active);
}

static void test_double_renewal_idempotent(void)
{
    irr_vc_t vc;
    irr_vc_init(&vc, NULL);
    irr_vc_boot(&vc, 1, 0);

    irr_vc_command(&vc, 1, IRR_VC_CMD_OPEN, 1000000, 0);
    /* Absolute extension: a retransmitted renewal yields the same expiry. */
    TEST_ASSERT_TRUE(irr_vc_command(&vc, 1, IRR_VC_CMD_RENEW, 500000, 100000));
    TEST_ASSERT_TRUE(irr_vc_command(&vc, 1, IRR_VC_CMD_RENEW, 500000, 100000));
    TEST_ASSERT_EQUAL_INT64(600000, vc.lease_expiry_us);
}

static void test_no_feedback_skips_mechanical(void)
{
    irr_vc_t vc;
    irr_vc_init(&vc, NULL);
    irr_vc_boot(&vc, 1, 0);

    irr_vc_command(&vc, 1, IRR_VC_CMD_OPEN, 1000000, 0);

    irr_vc_outputs_t out;
    irr_vc_inputs_t in = good(0);
    in.feedback_supported = false;
    irr_vc_step(&vc, &in, &out);
    /* No mechanical confirmation: open immediately, no mismatch claimed. */
    TEST_ASSERT_EQUAL_INT(IRR_VC_STATE_OPEN, out.state);
    TEST_ASSERT_FALSE(out.mechanical_mismatch);
    TEST_ASSERT_FALSE(out.mechanical_open);
}

static void test_mechanical_mismatch_stuck(void)
{
    irr_vc_t vc;
    irr_vc_init(&vc, NULL);
    irr_vc_boot(&vc, 1, 0);

    irr_vc_command(&vc, 1, IRR_VC_CMD_OPEN, 10000000, 0);

    /* Valve never leaves closed: stuck after the open timeout. */
    irr_vc_outputs_t out;
    irr_vc_inputs_t in = good(0);
    irr_vc_step(&vc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_VC_STATE_OPENING, out.state);

    in = good(600000); /* past 500 ms open timeout */
    irr_vc_step(&vc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_VC_STATE_FAULT, out.state);
    TEST_ASSERT_EQUAL_INT(IRR_VC_FAULT_STUCK, out.fault);
    TEST_ASSERT_FALSE(out.valve_energized);
}

static void test_missing_electrical_sensor(void)
{
    irr_vc_t vc;
    irr_vc_init(&vc, NULL);
    irr_vc_boot(&vc, 1, 0);

    irr_vc_command(&vc, 1, IRR_VC_CMD_OPEN, 1000000, 0);

    irr_vc_outputs_t out;
    irr_vc_inputs_t in = good(0);
    in.coil_current_ma.quality = IRR_QUALITY_INVALID; /* sensor gone */
    irr_vc_step(&vc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_VC_FAULT_SENSOR, out.fault);
    TEST_ASSERT_FALSE(out.valve_energized);
}

static void test_coil_diagnostic_fault(void)
{
    irr_vc_t vc;
    irr_vc_init(&vc, NULL);
    irr_vc_boot(&vc, 1, 0);

    irr_vc_command(&vc, 1, IRR_VC_CMD_OPEN, 1000000, 0);

    irr_vc_outputs_t out;
    irr_vc_inputs_t in = good(0);
    in.coil_ok = false; /* open/short coil diagnosed */
    irr_vc_step(&vc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_VC_FAULT_COIL, out.fault);
    TEST_ASSERT_FALSE(out.valve_energized);
}

static void test_led_and_identify(void)
{
    irr_vc_t vc;
    irr_vc_init(&vc, NULL);
    irr_vc_boot(&vc, 1, 0);

    irr_vc_outputs_t out;
    irr_vc_inputs_t in = good(0);
    irr_vc_step(&vc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_VC_LED_OFF, out.led);

    irr_vc_command(&vc, 1, IRR_VC_CMD_OPEN, 1000000, 0);
    in.open_feedback = true;
    in.closed_feedback = false;
    irr_vc_step(&vc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_VC_LED_ON, out.led);

    /* Identify overrides status for a bounded window. */
    irr_vc_command(&vc, 1, IRR_VC_CMD_IDENTIFY, 0, 0);
    in = good(0);
    in.open_feedback = true;
    in.closed_feedback = false;
    irr_vc_step(&vc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_VC_LED_IDENTIFY, out.led);
    TEST_ASSERT_TRUE(out.identify_active);
}

static void test_per_boot_counters(void)
{
    irr_vc_t vc;
    irr_vc_init(&vc, NULL);
    irr_vc_boot(&vc, 1, 0);

    irr_vc_command(&vc, 1, IRR_VC_CMD_OPEN, 10000000, 0);

    irr_vc_outputs_t out;
    irr_vc_inputs_t in = good(0);
    in.open_feedback = true;
    in.closed_feedback = false;
    irr_vc_step(&vc, &in, &out); /* -> OPEN, cycle counted */
    TEST_ASSERT_EQUAL_UINT32(1, out.cycles_this_boot);

    /* Energized time accumulates while open. */
    in = good(2000000);
    in.open_feedback = true;
    in.closed_feedback = false;
    irr_vc_step(&vc, &in, &out);
    TEST_ASSERT_EQUAL_UINT64(2000000, out.open_us_this_boot);
}

static void test_identity_persistence(void)
{
    uint8_t backing[128];
    memset(backing, 0xFF, sizeof(backing));
    irr_media_t media;
    irr_media_init(&media, IRR_MEDIA_FRAM, backing, sizeof(backing), 1);

    irr_vc_identity_t id;
    irr_vc_identity_init(&id, &media, 0, 64, 7);
    irr_vc_identity_load(&id);
    TEST_ASSERT_FALSE(id.loaded); /* no valid slot yet */
    TEST_ASSERT_EQUAL_UINT32(7, id.address);
    TEST_ASSERT_EQUAL_UINT32(0, id.boot_count);

    id.boot_count = 1;
    TEST_ASSERT_EQUAL_INT(0, irr_vc_identity_commit(&id));

    /* Reload from a fresh identity: address and boot count survive. */
    irr_vc_identity_t id2;
    irr_vc_identity_init(&id2, &media, 0, 64, 0);
    irr_vc_identity_load(&id2);
    TEST_ASSERT_TRUE(id2.loaded);
    TEST_ASSERT_EQUAL_UINT32(7, id2.address);
    TEST_ASSERT_EQUAL_UINT32(1, id2.boot_count);
}

static void test_bounded_flash_writes(void)
{
    uint8_t backing[128];
    memset(backing, 0xFF, sizeof(backing));
    irr_media_t media;
    irr_media_init(&media, IRR_MEDIA_FRAM, backing, sizeof(backing), 1);

    irr_vc_identity_t id;
    irr_vc_identity_init(&id, &media, 0, 64, 3);
    irr_vc_identity_load(&id);

    /* Two boots -> exactly two commits, regardless of valve activity. */
    id.boot_count = 1;
    irr_vc_identity_commit(&id);
    TEST_ASSERT_EQUAL_UINT32(1, id.store.last_commit);

    id.boot_count = 2;
    irr_vc_identity_commit(&id);
    TEST_ASSERT_EQUAL_UINT32(2, id.store.last_commit);

    /* The valve controller itself performs no flash writes. */
    irr_vc_t vc;
    irr_vc_init(&vc, NULL);
    irr_vc_boot(&vc, id.address, id.boot_count);
    for (int i = 0; i < 100; i++) {
        irr_vc_command(&vc, id.address, IRR_VC_CMD_OPEN, 1000000, (int64_t)i * 10);
        irr_vc_outputs_t out;
        irr_vc_inputs_t in = good((int64_t)i * 10);
        in.open_feedback = true;
        in.closed_feedback = false;
        irr_vc_step(&vc, &in, &out);
    }
    TEST_ASSERT_EQUAL_UINT32(2, id.store.last_commit);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_valve_off_at_boot);
    RUN_TEST(test_addressed_open);
    RUN_TEST(test_lease_expiry_deenergizes);
    RUN_TEST(test_stale_renewal_rejected);
    RUN_TEST(test_double_renewal_idempotent);
    RUN_TEST(test_no_feedback_skips_mechanical);
    RUN_TEST(test_mechanical_mismatch_stuck);
    RUN_TEST(test_missing_electrical_sensor);
    RUN_TEST(test_coil_diagnostic_fault);
    RUN_TEST(test_led_and_identify);
    RUN_TEST(test_per_boot_counters);
    RUN_TEST(test_identity_persistence);
    RUN_TEST(test_bounded_flash_writes);
    return UNITY_END();
}
