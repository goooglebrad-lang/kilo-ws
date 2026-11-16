// Requirements: VC-T-001, VC-T-002
#include "unity.h"

#include <string.h>

#include "controllers/vc/vc_controller.h"
#include "controllers/vc/vc_node.h"
#include "shared/comm/codec.h"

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

static void test_identified_open_replay_and_conflict(void)
{
    irr_vc_t vc;
    irr_vc_init(&vc, NULL);
    irr_vc_boot(&vc, 1, 0);
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_APPLIED,
        irr_vc_open_op(&vc, 1, 10, 1000, 3000, 100));
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_DUPLICATE,
        irr_vc_open_op(&vc, 1, 10, 1000, 3000, 500));
    TEST_ASSERT_EQUAL_INT64(1100, vc.lease_expiry_us);
    TEST_ASSERT_EQUAL_INT64(100, vc.transition_started_us);
    TEST_ASSERT_EQUAL_INT64(3100, vc.hard_deadline_us);
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_CONFLICT,
        irr_vc_open_op(&vc, 1, 10, 1001, 3000, 500));
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_CONFLICT,
        irr_vc_open_op(&vc, 1, 11, 1000, 3000, 500));
    TEST_ASSERT_EQUAL_UINT64(10, vc.operation_id);
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_STALE,
        irr_vc_open_op(&vc, 1, 10, 1000, 3000, 1100));
    TEST_ASSERT_EQUAL_INT(IRR_VC_STATE_CLOSING, vc.state);
    TEST_ASSERT_EQUAL_INT64(0, vc.lease_expiry_us);
}

static void test_identified_renewal_replay_and_hard_deadline(void)
{
    irr_vc_t vc;
    irr_vc_init(&vc, NULL);
    irr_vc_boot(&vc, 1, 0);
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_APPLIED,
        irr_vc_open_op(&vc, 1, 10, 1000, 2000, 0));
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_APPLIED,
        irr_vc_renew_op(&vc, 1, 10, 1, 1000, 500));
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_DUPLICATE,
        irr_vc_renew_op(&vc, 1, 10, 1, 1000, 900));
    TEST_ASSERT_EQUAL_INT64(1500, vc.lease_expiry_us);
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_CONFLICT,
        irr_vc_renew_op(&vc, 1, 10, 1, 1100, 900));
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_APPLIED,
        irr_vc_renew_op(&vc, 1, 10, 2, 3000, 1000));
    TEST_ASSERT_EQUAL_INT64(2000, vc.lease_expiry_us);
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_STALE,
        irr_vc_renew_op(&vc, 1, 10, 1, 1000, 1100));
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_STALE,
        irr_vc_renew_op(&vc, 1, 10, 3, 1000, 2000));
    TEST_ASSERT_EQUAL_INT(IRR_VC_STATE_CLOSING, vc.state);
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_STALE,
        irr_vc_renew_op(&vc, 1, 10, 2, 3000, 2100));
}

static void test_identified_close_wrong_operation_and_reopen(void)
{
    irr_vc_t vc;
    irr_vc_init(&vc, NULL);
    irr_vc_boot(&vc, 1, 0);
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_APPLIED,
        irr_vc_open_op(&vc, 1, 10, 1000, 2000, 0));
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_STALE,
        irr_vc_close_op(&vc, 1, 9, 100));
    TEST_ASSERT_EQUAL_INT(IRR_VC_STATE_OPENING, vc.state);
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_APPLIED,
        irr_vc_close_op(&vc, 1, 10, 100));
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_DUPLICATE,
        irr_vc_close_op(&vc, 1, 10, 200));
    TEST_ASSERT_EQUAL_INT64(100, vc.transition_started_us);
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_STALE,
        irr_vc_open_op(&vc, 1, 10, 1000, 2000, 200));
    irr_vc_reset(&vc);
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_STALE,
        irr_vc_open_op(&vc, 1, 10, 1000, 2000, 200));
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_APPLIED,
        irr_vc_open_op(&vc, 1, 11, 1000, 2000, 200));
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_STALE,
        irr_vc_close_op(&vc, 1, 10, 300));
    TEST_ASSERT_FALSE(irr_vc_command(&vc, 1, IRR_VC_CMD_OPEN, 10000, 300));
    TEST_ASSERT_TRUE(irr_vc_command(&vc, 1, IRR_VC_CMD_STOP, 0, 300));
    TEST_ASSERT_EQUAL_INT64(0, vc.lease_expiry_us);
}

static void test_identified_invalid_overflow_and_sequence_saturation(void)
{
    irr_vc_t vc;
    irr_vc_init(&vc, NULL);
    irr_vc_boot(&vc, 1, 0);
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_INVALID,
        irr_vc_open_op(&vc, 1, 0, 1000, 2000, 0));
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_INVALID,
        irr_vc_open_op(&vc, 1, 1, 0, 2000, 0));
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_INVALID,
        irr_vc_open_op(&vc, 1, 1, 1000, 0, 0));
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_INVALID,
        irr_vc_open_op(&vc, 2, 1, 1000, 2000, 0));
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_INVALID,
        irr_vc_open_op(&vc, 1, 1, UINT64_MAX, 2000, 0));
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_INVALID,
        irr_vc_open_op(&vc, 1, 1, 10, 20, INT64_MAX - 10));
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_APPLIED,
        irr_vc_open_op(&vc, 1, UINT64_MAX, 1000, 2000, 0));
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_APPLIED,
        irr_vc_renew_op(&vc, 1, UINT64_MAX, UINT32_MAX, 1000, 100));
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_INVALID,
        irr_vc_renew_op(&vc, 1, UINT64_MAX, 0, 1000, 200));
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_STALE,
        irr_vc_renew_op(&vc, 1, UINT64_MAX, 1, 1000, 200));
    TEST_ASSERT_EQUAL_INT64(1100, vc.lease_expiry_us);
}

static void test_identified_expiry_tick_keeps_fault_latched(void)
{
    irr_vc_t vc;
    irr_vc_init(&vc, NULL);
    irr_vc_boot(&vc, 1, 0);
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_APPLIED,
        irr_vc_open_op(&vc, 1, 1, 1000, 2000, 0));
    irr_vc_inputs_t in = good(1000);
    irr_vc_outputs_t out;
    in.coil_ok = false;
    irr_vc_step(&vc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_VC_STATE_FAULT, out.state);
    TEST_ASSERT_FALSE(out.valve_energized);
    TEST_ASSERT_FALSE(out.lease_active);
    TEST_ASSERT_TRUE(irr_vc_command(&vc, 1, IRR_VC_CMD_STOP, 0, 1000));
    TEST_ASSERT_EQUAL_INT(IRR_VC_STATE_FAULT, vc.state);
    irr_vc_reset(&vc);
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_STALE,
        irr_vc_open_op(&vc, 1, 1, 1000, 2000, 1001));
}

static void test_wire_command_binding_uses_identified_payload(void)
{
    irr_vc_t vc;
    irr_vc_init(&vc, NULL);
    irr_vc_boot(&vc, 1, 0);
    irr_vc_node_ctx_t ctx = {0};
    ctx.core = &vc;
    ctx.lease_us = 999999;
    irr_msg_t msg = {0};
    msg.type = IRR_MSG_OPEN;
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_INVALID,
        irr_vc_node_command_result(&ctx, &msg, 0));
    msg.u.vc_open.operation_id = 1;
    msg.u.vc_open.lease_us = 1000;
    msg.u.vc_open.max_total_us = 10000;
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_APPLIED,
        irr_vc_node_command_result(&ctx, &msg, 0));
    TEST_ASSERT_EQUAL_INT64(1000, vc.lease_expiry_us);
    memset(&msg, 0, sizeof(msg));
    msg.type = IRR_MSG_VC_RENEW;
    msg.u.vc_renew.operation_id = 1;
    msg.u.vc_renew.renewal_seq = 1;
    msg.u.vc_renew.permit_ms = 5;
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_APPLIED,
        irr_vc_node_command_result(&ctx, &msg, 500));
    TEST_ASSERT_EQUAL_INT64(5500, vc.lease_expiry_us);
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_DUPLICATE,
        irr_vc_node_command_result(&ctx, &msg, 1000));
    TEST_ASSERT_EQUAL_INT64(5500, vc.lease_expiry_us);
    msg.type = IRR_MSG_STATUS;
    irr_msg_t out = {0};
    TEST_ASSERT_TRUE(irr_vc_node_apply(&ctx, &msg, &out, 5500));
    TEST_ASSERT_FALSE(out.u.status_ack.open);
    msg.type = IRR_MSG_CLOSE;
    msg.u.vc_close.operation_id = 2;
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_STALE,
        irr_vc_node_command_result(&ctx, &msg, 5500));
}

static void test_close_before_open_fences_reordered_operation(void)
{
    irr_vc_t vc;
    irr_vc_init(&vc, NULL);
    irr_vc_boot(&vc, 1, 0);
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_APPLIED,
        irr_vc_close_op(&vc, 1, 10, 0));
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_STALE,
        irr_vc_open_op(&vc, 1, 10, 1000, 2000, 100));
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_APPLIED,
        irr_vc_open_op(&vc, 1, 11, 1000, 2000, 100));
    TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_STALE,
        irr_vc_close_op(&vc, 1, 12, 200));
    TEST_ASSERT_EQUAL_UINT64(11, vc.operation_id);
    TEST_ASSERT_EQUAL_INT64(1100, vc.lease_expiry_us);
}

static void test_vc_wire_sizes_and_malformed_frames(void)
{
    const irr_msg_type_t types[] = {IRR_MSG_OPEN, IRR_MSG_CLOSE, IRR_MSG_VC_RENEW};
    const size_t payload_sizes[] = {24u, 8u, 16u};
    for (size_t i = 0; i < sizeof(types) / sizeof(types[0]); ++i) {
        irr_msg_t msg = {0};
        msg.type = types[i];
        if (msg.type == IRR_MSG_OPEN) {
            msg.u.vc_open.operation_id = 42;
            msg.u.vc_open.lease_us = 1000;
            msg.u.vc_open.max_total_us = 2000;
        } else if (msg.type == IRR_MSG_CLOSE) {
            msg.u.vc_close.operation_id = 42;
        } else {
            msg.u.vc_renew.operation_id = 42;
            msg.u.vc_renew.renewal_seq = 1;
            msg.u.vc_renew.permit_ms = 1;
        }
        TEST_ASSERT_EQUAL_UINT(payload_sizes[i], irr_msg_payload_size(types[i]));
        uint8_t bytes[IRR_CODEC_MAX_SIZE] = {0};
        size_t len = 0;
        TEST_ASSERT_EQUAL_INT(IRR_CODEC_OK,
            irr_msg_pack(&msg, bytes, sizeof(bytes), &len));
        TEST_ASSERT_EQUAL_UINT(payload_sizes[i] + 5u, len);
        TEST_ASSERT_TRUE(len <= IRR_CODEC_MAX_SIZE);
        irr_msg_t decoded = {0};
        TEST_ASSERT_EQUAL_INT(IRR_CODEC_OK, irr_msg_unpack(bytes, len, &decoded));
        TEST_ASSERT_EQUAL_UINT64(42, decoded.u.vc_close.operation_id);
        for (size_t cut = 0; cut < len; ++cut) {
            TEST_ASSERT_NOT_EQUAL(IRR_CODEC_OK, irr_msg_unpack(bytes, cut, &decoded));
        }
        bytes[len] = 0;
        TEST_ASSERT_NOT_EQUAL(IRR_CODEC_OK, irr_msg_unpack(bytes, len + 1, &decoded));
        bytes[2] ^= 1u;
        TEST_ASSERT_EQUAL_INT(IRR_CODEC_ERR_CRC, irr_msg_unpack(bytes, len, &decoded));
    }
}

static void assert_result_ack(irr_vc_node_ctx_t *ctx, const irr_msg_t *msg,
                             irr_time_us now, uint64_t operation_id, uint8_t result)
{
    irr_msg_t out = {0};
    TEST_ASSERT_TRUE(irr_vc_node_apply(ctx, msg, &out, now));
    TEST_ASSERT_EQUAL_INT(IRR_MSG_COMMAND_RESULT, out.type);
    TEST_ASSERT_EQUAL_UINT8(msg->type, out.u.command_result.command);
    TEST_ASSERT_EQUAL_UINT64(operation_id, out.u.command_result.operation_id);
    TEST_ASSERT_EQUAL_UINT8(result, out.u.command_result.result);
}

static void test_vc_command_result_ack_acceptance_and_refusal(void)
{
    irr_vc_t vc;
    irr_vc_init(&vc, NULL);
    irr_vc_boot(&vc, 1, 0);
    irr_vc_node_ctx_t ctx = {0};
    ctx.core = &vc;
    irr_msg_t msg = {0};
    msg.type = IRR_MSG_OPEN;
    assert_result_ack(&ctx, &msg, 0, 0, IRR_COMMAND_RESULT_INVALID);
    msg.u.vc_open.operation_id = 42;
    msg.u.vc_open.lease_us = 1000000;
    msg.u.vc_open.max_total_us = 5000000;
    assert_result_ack(&ctx, &msg, 0, 42, IRR_COMMAND_RESULT_APPLIED);
    assert_result_ack(&ctx, &msg, 100, 42, IRR_COMMAND_RESULT_DUPLICATE);
    TEST_ASSERT_EQUAL_INT64(1000000, vc.lease_expiry_us);
    msg.u.vc_open.lease_us++;
    assert_result_ack(&ctx, &msg, 100, 42, IRR_COMMAND_RESULT_CONFLICT);
    msg.u.vc_open.operation_id = 41;
    assert_result_ack(&ctx, &msg, 100, 41, IRR_COMMAND_RESULT_STALE);

    msg.type = IRR_MSG_STATUS;
    irr_msg_t out = {0};
    TEST_ASSERT_TRUE(irr_vc_node_apply(&ctx, &msg, &out, 100));
    TEST_ASSERT_EQUAL_UINT64(42, out.u.status_ack.operation_id);
    TEST_ASSERT_EQUAL_UINT8(IRR_VC_STATE_OPENING, out.u.status_ack.electrical_state);
    TEST_ASSERT_EQUAL_UINT8(IRR_VC_FAULT_NONE, out.u.status_ack.fault);
    TEST_ASSERT_TRUE(out.u.status_ack.open); /* Commanded, not mechanically proven. */
    TEST_ASSERT_TRUE(out.u.status_ack.lease_active);
    TEST_ASSERT_EQUAL_UINT8(IRR_VALIDITY_UNKNOWN, out.u.status_ack.position_validity);

    msg.type = IRR_MSG_VC_RENEW;
    msg.u.vc_renew.operation_id = 42;
    msg.u.vc_renew.renewal_seq = 1;
    msg.u.vc_renew.permit_ms = 2000;
    assert_result_ack(&ctx, &msg, 200, 42, IRR_COMMAND_RESULT_APPLIED);
    assert_result_ack(&ctx, &msg, 300, 42, IRR_COMMAND_RESULT_DUPLICATE);
    TEST_ASSERT_EQUAL_INT64(2000200, vc.lease_expiry_us);
    msg.type = IRR_MSG_CLOSE;
    msg.u.vc_close.operation_id = 41;
    assert_result_ack(&ctx, &msg, 400, 41, IRR_COMMAND_RESULT_STALE);
    TEST_ASSERT_EQUAL_INT(IRR_VC_STATE_OPENING, vc.state);
    msg.u.vc_close.operation_id = 42;
    assert_result_ack(&ctx, &msg, 400, 42, IRR_COMMAND_RESULT_APPLIED);
    assert_result_ack(&ctx, &msg, 500, 42, IRR_COMMAND_RESULT_DUPLICATE);
    TEST_ASSERT_EQUAL_INT64(400, vc.transition_started_us);
}

static void test_vc_stop_all_terminal_and_fault_preserving(void)
{
    irr_vc_t vc;
    irr_vc_init(&vc, NULL);
    irr_vc_boot(&vc, 1, 0);
    irr_vc_node_ctx_t ctx = {0};
    ctx.core = &vc;
    irr_msg_t msg = {0};
    msg.type = IRR_MSG_OPEN;
    msg.u.vc_open.operation_id = 42;
    msg.u.vc_open.lease_us = 1000000;
    msg.u.vc_open.max_total_us = 5000000;
    assert_result_ack(&ctx, &msg, 0, 42, IRR_COMMAND_RESULT_APPLIED);
    msg.type = IRR_MSG_CLOSE;
    msg.u.vc_close.operation_id = 43;
    assert_result_ack(&ctx, &msg, 100, 43, IRR_COMMAND_RESULT_STALE);
    TEST_ASSERT_TRUE(vc.lease_expiry_us > 0);
    msg.type = IRR_MSG_STOP_ALL;
    assert_result_ack(&ctx, &msg, 200, 42, IRR_COMMAND_RESULT_APPLIED);
    TEST_ASSERT_EQUAL_INT(IRR_VC_STATE_CLOSING, vc.state);
    TEST_ASSERT_EQUAL_INT64(0, vc.lease_expiry_us);
    assert_result_ack(&ctx, &msg, 300, 42, IRR_COMMAND_RESULT_APPLIED);
    TEST_ASSERT_EQUAL_INT64(200, vc.transition_started_us);
    irr_vc_inputs_t in = good(300);
    in.feedback_supported = false;
    irr_vc_outputs_t out;
    irr_vc_step(&vc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_VC_STATE_IDLE, out.state);
    TEST_ASSERT_FALSE(out.valve_energized);
    TEST_ASSERT_FALSE(out.lease_active);
    msg.type = IRR_MSG_VC_RENEW;
    msg.u.vc_renew.operation_id = 42;
    msg.u.vc_renew.renewal_seq = 1;
    msg.u.vc_renew.permit_ms = 1000;
    assert_result_ack(&ctx, &msg, 400, 42, IRR_COMMAND_RESULT_STALE);
    msg.type = IRR_MSG_OPEN;
    msg.u.vc_open.operation_id = 42;
    msg.u.vc_open.lease_us = 1000000;
    msg.u.vc_open.max_total_us = 5000000;
    assert_result_ack(&ctx, &msg, 400, 42, IRR_COMMAND_RESULT_STALE);
    msg.u.vc_open.operation_id = 43;
    assert_result_ack(&ctx, &msg, 400, 43, IRR_COMMAND_RESULT_APPLIED);
    in = good(500);
    in.coil_ok = false;
    irr_vc_step(&vc, &in, &out);
    TEST_ASSERT_EQUAL_INT(IRR_VC_STATE_FAULT, vc.state);
    msg.type = IRR_MSG_STOP_ALL;
    assert_result_ack(&ctx, &msg, 600, 43, IRR_COMMAND_RESULT_APPLIED);
    TEST_ASSERT_EQUAL_INT(IRR_VC_STATE_FAULT, vc.state);
    TEST_ASSERT_EQUAL_INT(IRR_VC_FAULT_COIL, vc.fault);
    TEST_ASSERT_EQUAL_INT64(0, vc.lease_expiry_us);
    msg.type = IRR_MSG_STATUS;
    irr_msg_t status = {0};
    TEST_ASSERT_TRUE(irr_vc_node_apply(&ctx, &msg, &status, 600));
    TEST_ASSERT_FALSE(status.u.status_ack.open);
    TEST_ASSERT_FALSE(status.u.status_ack.lease_active);
    TEST_ASSERT_EQUAL_UINT8(IRR_VC_STATE_FAULT, status.u.status_ack.electrical_state);
    TEST_ASSERT_EQUAL_UINT8(IRR_VC_FAULT_COIL, status.u.status_ack.fault);
    TEST_ASSERT_EQUAL_UINT8(IRR_VALIDITY_UNKNOWN, status.u.status_ack.position_validity);
    msg.type = IRR_MSG_OPEN;
    msg.u.vc_open.operation_id = 44;
    msg.u.vc_open.lease_us = 1000000;
    msg.u.vc_open.max_total_us = 5000000;
    assert_result_ack(&ctx, &msg, 600, 44, IRR_COMMAND_RESULT_FAULT);
}

static void test_energized_accounting_expiry_dispatch_order(void)
{
    for (unsigned path = 0; path < 4; ++path) {
        irr_vc_t vc;
        irr_vc_init(&vc, NULL);
        irr_vc_boot(&vc, 1, 0);
        TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_APPLIED,
            irr_vc_open_op(&vc, 1, 1, 1000, 1000, 0));
        irr_vc_inputs_t in = good(0);
        in.feedback_supported = false;
        irr_vc_outputs_t out;
        irr_vc_step(&vc, &in, &out);
        irr_time_us end = path == 3 ? 1500 : 1000;
        if (path == 1) {
            irr_vc_node_ctx_t ctx = {0};
            ctx.core = &vc;
            irr_msg_t status = {0}, reply = {0};
            status.type = IRR_MSG_STATUS;
            TEST_ASSERT_TRUE(irr_vc_node_apply(&ctx, &status, &reply, end));
            TEST_ASSERT_FALSE(reply.u.status_ack.open);
            TEST_ASSERT_TRUE(irr_vc_node_apply(&ctx, &status, &reply, end));
        } else if (path >= 2) {
            TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_STALE,
                irr_vc_renew_op(&vc, 1, 1, 1, 1000, end));
            TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_STALE,
                irr_vc_renew_op(&vc, 1, 1, 1, 1000, end));
        }
        in.now_us = end;
        irr_vc_step(&vc, &in, &out);
        /* Late service counts the output actually held until service. */
        TEST_ASSERT_EQUAL_UINT64((uint64_t)end, out.open_us_this_boot);
        TEST_ASSERT_FALSE(out.valve_energized);
        TEST_ASSERT_FALSE(out.lease_active);
        in.now_us += 500;
        irr_vc_step(&vc, &in, &out);
        TEST_ASSERT_EQUAL_UINT64((uint64_t)end, out.open_us_this_boot);
    }
}

static void test_energized_accounting_close_stop_and_new_open(void)
{
    for (unsigned path = 0; path < 3; ++path) {
        irr_vc_t vc;
        irr_vc_init(&vc, NULL);
        irr_vc_boot(&vc, 1, 0);
        bool local = path != 0;
        if (local) {
            TEST_ASSERT_TRUE(irr_vc_command(&vc, 1, IRR_VC_CMD_OPEN, 5000, 100));
        } else {
            TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_APPLIED,
                irr_vc_open_op(&vc, 1, 1, 5000, 5000, 100));
        }
        irr_vc_inputs_t in = good(100);
        in.feedback_supported = false;
        irr_vc_outputs_t out;
        if (local) {
            irr_vc_step(&vc, &in, &out);
        } /* Identified CLOSE also covers OPENING before its first step. */
        if (local) {
            irr_vc_command_kind_t cmd = path == 1 ? IRR_VC_CMD_CLOSE : IRR_VC_CMD_STOP;
            TEST_ASSERT_TRUE(irr_vc_command(&vc, 1, cmd, 0, 400));
            TEST_ASSERT_TRUE(irr_vc_command(&vc, 1, cmd, 0, 500));
        } else {
            TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_APPLIED,
                irr_vc_close_op(&vc, 1, 1, 400));
            TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_DUPLICATE,
                irr_vc_close_op(&vc, 1, 1, 500));
        }
        TEST_ASSERT_EQUAL_UINT64(300, vc.open_us_this_boot);
        in.now_us = 1000;
        irr_vc_step(&vc, &in, &out);
        TEST_ASSERT_EQUAL_UINT64(300, out.open_us_this_boot);
        if (local) {
            TEST_ASSERT_TRUE(irr_vc_command(&vc, 1, IRR_VC_CMD_OPEN, 5000, 2000));
        } else {
            TEST_ASSERT_EQUAL_INT(IRR_VC_RESULT_APPLIED,
                irr_vc_open_op(&vc, 1, 2, 5000, 5000, 2000));
        }
        in.now_us = 2200;
        irr_vc_step(&vc, &in, &out);
        TEST_ASSERT_EQUAL_UINT64(500, out.open_us_this_boot);
    }
}

static void test_energized_accounting_backward_time_and_saturation(void)
{
    irr_vc_t vc;
    irr_vc_init(&vc, NULL);
    irr_vc_boot(&vc, 1, 0);
    TEST_ASSERT_TRUE(irr_vc_command(&vc, 1, IRR_VC_CMD_OPEN, 5000, 100));
    irr_vc_inputs_t in = good(300);
    in.feedback_supported = false;
    irr_vc_outputs_t out;
    irr_vc_step(&vc, &in, &out);
    TEST_ASSERT_EQUAL_UINT64(200, out.open_us_this_boot);
    in.now_us = -1;
    irr_vc_step(&vc, &in, &out);
    in.now_us = 200;
    irr_vc_step(&vc, &in, &out);
    TEST_ASSERT_EQUAL_INT64(300, vc.open_started_us);
    TEST_ASSERT_EQUAL_UINT64(200, out.open_us_this_boot);
    /* A repeated local OPEN must credit elapsed output before resetting intent. */
    TEST_ASSERT_TRUE(irr_vc_command(&vc, 1, IRR_VC_CMD_OPEN, 5000, 400));
    TEST_ASSERT_EQUAL_UINT64(300, vc.open_us_this_boot);
    TEST_ASSERT_TRUE(irr_vc_command(&vc, 1, IRR_VC_CMD_OPEN, 5000, 200));
    TEST_ASSERT_EQUAL_INT64(400, vc.open_started_us);
    in.now_us = 500;
    irr_vc_step(&vc, &in, &out);
    TEST_ASSERT_EQUAL_UINT64(400, out.open_us_this_boot);
    vc.open_us_this_boot = UINT64_MAX - 50;
    TEST_ASSERT_TRUE(irr_vc_command(&vc, 1, IRR_VC_CMD_CLOSE, 0, 600));
    TEST_ASSERT_EQUAL_UINT64(UINT64_MAX, vc.open_us_this_boot);
    in.now_us = 700;
    irr_vc_step(&vc, &in, &out);
    TEST_ASSERT_EQUAL_UINT64(UINT64_MAX, out.open_us_this_boot);
    TEST_ASSERT_TRUE(irr_vc_command(&vc, 1, IRR_VC_CMD_OPEN, 5000, 800));
    in.now_us = 900;
    irr_vc_step(&vc, &in, &out);
    TEST_ASSERT_EQUAL_UINT64(UINT64_MAX, out.open_us_this_boot);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_valve_off_at_boot);
    RUN_TEST(test_energized_accounting_expiry_dispatch_order);
    RUN_TEST(test_energized_accounting_close_stop_and_new_open);
    RUN_TEST(test_energized_accounting_backward_time_and_saturation);
    RUN_TEST(test_vc_command_result_ack_acceptance_and_refusal);
    RUN_TEST(test_vc_stop_all_terminal_and_fault_preserving);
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
    RUN_TEST(test_identified_open_replay_and_conflict);
    RUN_TEST(test_identified_renewal_replay_and_hard_deadline);
    RUN_TEST(test_identified_close_wrong_operation_and_reopen);
    RUN_TEST(test_identified_invalid_overflow_and_sequence_saturation);
    RUN_TEST(test_identified_expiry_tick_keeps_fault_latched);
    RUN_TEST(test_wire_command_binding_uses_identified_payload);
    RUN_TEST(test_close_before_open_fences_reordered_operation);
    RUN_TEST(test_vc_wire_sizes_and_malformed_frames);
    return UNITY_END();
}
