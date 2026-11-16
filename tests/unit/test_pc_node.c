// Requirements: COM-T-009, PC-T-007
#include "unity.h"

#include <string.h>

#include "controllers/pc/pc_controller.h"
#include "controllers/pc/pc_node.h"
#include "shared/comm/bus_byte_link.h"
#include "shared/comm/link.h"
#include "shared/comm/master_runtime.h"
#include "shared/comm/message.h"
#include "shared/comm/node_runtime.h"
#include "shared/comm/pc_status_poll.h"
#include "shared/comm/transport.h"

#define PC_ADDR ((uint8_t)1u)
#define BYTE_US 100

static irr_bus_t bus;
static irr_master_t master;
static irr_byte_link_t master_link;
static irr_bus_byte_link_ctx_t master_link_ctx;

static irr_node_t node;
static irr_byte_link_t node_link;
static irr_bus_byte_link_ctx_t node_link_ctx;
static irr_pc_t pc;
static irr_pc_node_ctx_t pc_ctx;
static irr_time_us now_us;

static irr_msg_t got;
static irr_master_rx_meta_t got_meta;
static bool got_pending;
static irr_msg_type_t expected_type;

void setUp(void)
{
    irr_pc_config_t cfg;

    memset(&bus, 0, sizeof(bus));
    irr_bus_init(&bus);
    (void)irr_bus_add_node(&bus, IRR_LINK_ADDR_MASTER);
    (void)irr_bus_add_node(&bus, PC_ADDR);

    irr_bus_byte_link_init(&master_link, &master_link_ctx, &bus,
                           IRR_LINK_ADDR_MASTER);
    irr_master_init(&master, &master_link, IRR_LINK_ADDR_MASTER);

    irr_pc_config_default(&cfg);
    irr_pc_init(&pc, &cfg);
    irr_pc_reset(&pc, 0);

    memset(&pc_ctx, 0, sizeof(pc_ctx));
    pc_ctx.core = &pc;
    pc_ctx.serial = 0x00000A0Au;

    irr_bus_byte_link_init(&node_link, &node_link_ctx, &bus, PC_ADDR);
    irr_node_init(&node, &node_link, PC_ADDR, irr_pc_node_apply, &pc_ctx);

    memset(&got, 0, sizeof(got));
    memset(&got_meta, 0, sizeof(got_meta));
    got_pending = false;
    expected_type = IRR_MSG_COUNT;
    now_us = 0;
}

void tearDown(void) {}

static void beat(void)
{
    irr_msg_t m;
    irr_bus_step(&bus);
    if (irr_master_receive_meta(&master, &m, &got_meta)) {
        got = m;
        got_pending = true;
    }
    irr_node_tick(&node, now_us);
    now_us += BYTE_US;
}

typedef bool (*done_fn)(void);

static void drive_until(done_fn done, int max_beats)
{
    int i;
    for (i = 0; i < max_beats; i++) {
        beat();
        if (done()) {
            return;
        }
    }
    TEST_FAIL_MESSAGE("drive_until: predicate never satisfied");
}

static bool got_expected(void)
{
    if (got_pending && got.type == expected_type) {
        got_pending = false;
        return true;
    }
    return false;
}

static void step_pc(uint64_t pulses, bool flow_ok, bool flowing,
                    irr_time_us now)
{
    irr_pc_inputs_t in;
    irr_pc_outputs_t out;

    memset(&in, 0, sizeof(in));
    in.pressure_in_pa.value = 300000;
    in.pressure_in_pa.quality = IRR_QUALITY_VALID;
    in.pressure_out_pa.value = 300000;
    in.pressure_out_pa.quality = IRR_QUALITY_VALID;
    in.flow_lps.value = flowing ? 500 : 0;
    in.flow_lps.scale = -3;
    in.flow_lps.quality = flow_ok ? IRR_QUALITY_VALID : IRR_QUALITY_INVALID;
    in.tank_level.value = 1000;
    in.tank_level.quality = IRR_QUALITY_VALID;
    in.flow_pulses = pulses;
    in.flow_sensor_ok = flow_ok;
    in.reserve_pump_installed = true;
    in.isolation_available = true;
    in.isolation_verified = true;
    in.now_us = now;
    irr_pc_step(&pc, &in, &out);
}

static void step_pc_wet(irr_time_us now)
{
    irr_pc_inputs_t in;
    irr_pc_outputs_t out;

    memset(&in, 0, sizeof(in));
    in.pressure_in_pa.value = 300000;
    in.pressure_in_pa.quality = IRR_QUALITY_VALID;
    in.pressure_out_pa.value = 300000;
    in.pressure_out_pa.quality = IRR_QUALITY_VALID;
    in.flow_lps.value = 0;
    in.flow_lps.scale = -3;
    in.flow_lps.quality = IRR_QUALITY_VALID;
    in.tank_level.value = 1000;
    in.tank_level.quality = IRR_QUALITY_VALID;
    in.flow_sensor_ok = true;
    in.reserve_pump_installed = true;
    in.isolation_available = true;
    in.isolation_verified = true;
    in.enclosure_wet = true;
    in.now_us = now;
    irr_pc_step(&pc, &in, &out);
}

static void test_hello_ack_role_pc(void)
{
    irr_master_send(&master, IRR_LINK_ADDR_BROADCAST, IRR_MSG_HELLO);
    expected_type = IRR_MSG_HELLO_ACK;
    drive_until(got_expected, 500);

    TEST_ASSERT_EQUAL_UINT8(IRR_DEV_ROLE_PC, got.u.hello_ack.role);
    TEST_ASSERT_EQUAL_UINT32(0x00000A0Au, got.u.hello_ack.serial);
}

static void test_start_status_stop(void)
{
    irr_msg_t start;

    memset(&start, 0, sizeof(start));
    start.type = IRR_MSG_PC_START;
    start.u.pc_start.operation_id = 1;
    start.u.pc_start.valve_index = 0;
    start.u.pc_start.volume_ul = 5000u;
    start.u.pc_start.timeout_ms = 1000;
    start.u.pc_start.permit_ms = 1000;

    TEST_ASSERT_TRUE(irr_master_send_msg(&master, PC_ADDR, &start));
    expected_type = IRR_MSG_COMMAND_RESULT;
    drive_until(got_expected, 500);
    TEST_ASSERT_EQUAL_UINT8(IRR_COMMAND_RESULT_APPLIED, got.u.command_result.result);
    TEST_ASSERT_EQUAL(IRR_PC_STATE_PRIMING, pc.state);

    irr_master_send(&master, PC_ADDR, IRR_MSG_PC_STATUS);
    expected_type = IRR_MSG_PC_STATUS_ACK;
    drive_until(got_expected, 500);
    TEST_ASSERT_EQUAL_UINT64(1,
                             got.u.pc_status_ack.operation_id);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)IRR_PC_STATE_PRIMING, got.u.pc_status_ack.state);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)IRR_PC_FAULT_NONE, got.u.pc_status_ack.fault);
    TEST_ASSERT_EQUAL_UINT8(0, got.u.pc_status_ack.dose_complete);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN,
                             got.u.pc_status_ack.dose_ul);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)IRR_VALIDITY_UNKNOWN,
                            got.u.pc_status_ack.dose_validity);

    irr_msg_t stop = {0};
    stop.type = IRR_MSG_PC_STOP;
    stop.u.pc_stop.operation_id = 1;
    TEST_ASSERT_TRUE(irr_master_send_msg(&master, PC_ADDR, &stop));
    expected_type = IRR_MSG_COMMAND_RESULT;
    drive_until(got_expected, 500);
    TEST_ASSERT_EQUAL_UINT8(IRR_MSG_PC_STOP, got.u.command_result.command);
    TEST_ASSERT_EQUAL_UINT8(IRR_COMMAND_RESULT_APPLIED, got.u.command_result.result);
    TEST_ASSERT_EQUAL(IRR_PC_STATE_COASTING, pc.state);
}

static void send_start_frame(const irr_msg_t *start)
{
    uint32_t before = node.rx_frames;
    TEST_ASSERT_TRUE(irr_master_send_msg(&master, PC_ADDR, start));
    for (int i = 0; i < 500; i++) {
        beat();
    }
    TEST_ASSERT_EQUAL_UINT32(before + 1, node.rx_frames);
    TEST_ASSERT_EQUAL_INT(IRR_MSG_COMMAND_RESULT, got.type);
    TEST_ASSERT_EQUAL_UINT8(IRR_MSG_PC_START, got.u.command_result.command);
    TEST_ASSERT_EQUAL_UINT64(start->u.pc_start.operation_id,
                            got.u.command_result.operation_id);
    got_pending = false;
}

/* Send a frame and return the node's receipt time (the `now_us` used when the
 * frame was applied). */
static irr_time_us send_msg_frame(const irr_msg_t *msg)
{
    uint32_t before = node.rx_frames;
    TEST_ASSERT_TRUE(irr_master_send_msg(&master, PC_ADDR, msg));
    for (int i = 0; i < 500; i++) {
        irr_time_us applied_us = now_us;
        beat();
        if (node.rx_frames > before) {
            expected_type = IRR_MSG_COMMAND_RESULT;
            drive_until(got_expected, 500);
            TEST_ASSERT_EQUAL_UINT8(msg->type, got.u.command_result.command);
            return applied_us;
        }
    }
    TEST_FAIL_MESSAGE("send_msg_frame: frame never applied");
    return 0;
}

static void poll_status(uint64_t *operation_id, uint8_t *state)
{
    TEST_ASSERT_TRUE(irr_master_send(&master, PC_ADDR, IRR_MSG_PC_STATUS));
    expected_type = IRR_MSG_PC_STATUS_ACK;
    drive_until(got_expected, 500);
    if (operation_id != NULL) {
        *operation_id = got.u.pc_status_ack.operation_id;
    }
    if (state != NULL) {
        *state = got.u.pc_status_ack.state;
    }
}

static void test_status_ack_carries_active_operation_id(void)
{
    irr_msg_t start;
    uint64_t operation_id = 0;
    uint8_t state = 0;

    memset(&start, 0, sizeof(start));
    start.type = IRR_MSG_PC_START;
    start.u.pc_start.operation_id = 42;
    start.u.pc_start.valve_index = 1;
    start.u.pc_start.volume_ul = 5000;
    start.u.pc_start.timeout_ms = 30000;
    start.u.pc_start.permit_ms = 5000;
    send_start_frame(&start);

    poll_status(&operation_id, &state);
    TEST_ASSERT_EQUAL_UINT64(42u, operation_id);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)IRR_PC_STATE_PRIMING, state);

    /* A local re-arm must not cancel the active operation. */
    const irr_time_us t0 = pc.prime_started_us;
    TEST_ASSERT_FALSE(irr_pc_reset(&pc, t0));
    poll_status(&operation_id, &state);
    TEST_ASSERT_EQUAL_UINT64(42u, operation_id);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)IRR_PC_STATE_PRIMING, state);

    /* Drive the operation to a clean verified stop, then re-arm. */
    step_pc(0u, true, true, t0 + 2000000);
    step_pc(10u, true, true, t0 + 2100000);
    step_pc(10u, true, false, t0 + 4000000);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_STOPPED, pc.state);
    TEST_ASSERT_TRUE(pc.stop_verified);
    TEST_ASSERT_TRUE(pc.dose_complete);
    TEST_ASSERT_TRUE(irr_pc_reset(&pc, t0 + 4100000));

    /* A clean local re-arm discards the terminal operation identity: the
     * report carries no identity and the master must treat it as unattributed
     * rather than current. (The admission high-water mark is separate.) */
    poll_status(&operation_id, &state);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_ID_NONE, operation_id);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)IRR_PC_STATE_IDLE, state);

    start.u.pc_start.operation_id = 43;
    send_start_frame(&start);
    poll_status(&operation_id, &state);
    TEST_ASSERT_EQUAL_UINT64(43u, operation_id);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)IRR_PC_STATE_PRIMING, state);
}

static void test_wire_replay_preserves_receipt_deadlines(void)
{
    irr_msg_t start;
    memset(&start, 0, sizeof(start));
    start.type = IRR_MSG_PC_START;
    start.u.pc_start.operation_id = 42;
    start.u.pc_start.valve_index = 3;
    start.u.pc_start.volume_ul = 5000;
    start.u.pc_start.timeout_ms = 30000;
    start.u.pc_start.permit_ms = 5000;

    /* The node clock need not share the master's epoch. */
    now_us = 700000000;
    send_start_frame(&start);
    TEST_ASSERT_EQUAL_UINT64(42, pc.active_operation_id);
    TEST_ASSERT_EQUAL_UINT32(3, pc.order.valve_index);
    irr_time_us deadline = pc.order.deadline;
    irr_time_us permit = pc.order.permit_expiry;
    irr_time_us received = pc.prime_started_us;
    TEST_ASSERT_EQUAL_INT64(30000000, deadline - received);
    TEST_ASSERT_EQUAL_INT64(5000000, permit - received);

    now_us += 1000000;
    send_start_frame(&start);
    TEST_ASSERT_EQUAL_INT64(deadline, pc.order.deadline);
    TEST_ASSERT_EQUAL_INT64(permit, pc.order.permit_expiry);
    TEST_ASSERT_EQUAL_INT64(received, pc.prime_started_us);

    start.u.pc_start.operation_id = 43;
    send_start_frame(&start);
    TEST_ASSERT_EQUAL_UINT64(42, pc.active_operation_id);
    TEST_ASSERT_EQUAL_INT64(deadline, pc.order.deadline);
    TEST_ASSERT_EQUAL_INT64(permit, pc.order.permit_expiry);
}

static void test_pc_stop_is_operation_scoped(void)
{
    irr_msg_t start;
    irr_msg_t stop;

    memset(&start, 0, sizeof(start));
    start.type = IRR_MSG_PC_START;
    start.u.pc_start.operation_id = 42;
    start.u.pc_start.valve_index = 0;
    start.u.pc_start.volume_ul = 5000;
    start.u.pc_start.timeout_ms = 30000;
    start.u.pc_start.permit_ms = 5000;
    send_start_frame(&start);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_PRIMING, pc.state);

    /* A stale STOP for the previous operation must not stop the new one. */
    memset(&stop, 0, sizeof(stop));
    stop.type = IRR_MSG_PC_STOP;
    stop.u.pc_stop.operation_id = 41;
    (void)send_msg_frame(&stop);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_PRIMING, pc.state);
    TEST_ASSERT_EQUAL_UINT64(42, pc.active_operation_id);

    /* The matching operation-scoped STOP is accepted. */
    stop.u.pc_stop.operation_id = 42;
    (void)send_msg_frame(&stop);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_COASTING, pc.state);
}

static void test_pc_renew_is_operation_scoped_and_relative(void)
{
    irr_msg_t start;
    irr_msg_t renew;

    memset(&start, 0, sizeof(start));
    start.type = IRR_MSG_PC_START;
    start.u.pc_start.operation_id = 42;
    start.u.pc_start.valve_index = 0;
    start.u.pc_start.volume_ul = 100000;
    start.u.pc_start.timeout_ms = 30000;
    start.u.pc_start.permit_ms = 5000;

    /* Unrelated node boot epoch: renewal must be relative to this receipt. */
    now_us = 700000000;
    send_start_frame(&start);
    const irr_time_us received = pc.prime_started_us;
    const irr_time_us deadline = pc.order.deadline;
    const irr_time_us initial_permit = pc.order.permit_expiry;
    TEST_ASSERT_EQUAL_INT64(received + 30000000, deadline);
    TEST_ASSERT_EQUAL_INT64(received + 5000000, initial_permit);

    /* A stale/mismatched renewal is ignored. */
    memset(&renew, 0, sizeof(renew));
    renew.type = IRR_MSG_PC_RENEW;
    renew.u.pc_renew.operation_id = 41;
    renew.u.pc_renew.renewal_seq = 1u;
    renew.u.pc_renew.permit_ms = 20000;
    (void)send_msg_frame(&renew);
    TEST_ASSERT_EQUAL_INT64(initial_permit, pc.order.permit_expiry);

    /* A matched renewal cannot extend the original local run deadline. */
    renew.u.pc_renew.operation_id = 42;
    renew.u.pc_renew.renewal_seq = 1u;
    renew.u.pc_renew.permit_ms = 60000;
    (void)send_msg_frame(&renew);
    TEST_ASSERT_EQUAL_INT64(deadline, pc.order.permit_expiry);

    /* A duplicate of that transaction cannot shorten the accepted expiry. */
    renew.u.pc_renew.permit_ms = 1000;
    (void)send_msg_frame(&renew);
    TEST_ASSERT_EQUAL_INT64(deadline, pc.order.permit_expiry);
}

static void test_pc_duplicate_and_stale_renewal_fenced(void)
{
    irr_msg_t start;
    irr_msg_t renew;

    memset(&start, 0, sizeof(start));
    start.type = IRR_MSG_PC_START;
    start.u.pc_start.operation_id = 42;
    start.u.pc_start.valve_index = 0;
    start.u.pc_start.volume_ul = 100000;
    start.u.pc_start.timeout_ms = 30000;
    start.u.pc_start.permit_ms = 5000;

    now_us = 700000000;
    send_start_frame(&start);
    const irr_time_us deadline = pc.order.deadline;

    memset(&renew, 0, sizeof(renew));
    renew.type = IRR_MSG_PC_RENEW;
    renew.u.pc_renew.operation_id = 42;
    renew.u.pc_renew.renewal_seq = 1u;
    renew.u.pc_renew.permit_ms = 10000;
    const irr_time_us first_receipt = send_msg_frame(&renew);
    const irr_time_us accepted = first_receipt + 10000000;
    TEST_ASSERT_TRUE(accepted < deadline);
    TEST_ASSERT_EQUAL_INT64(accepted, pc.order.permit_expiry);

    /* Delayed retransmission of sequence 1 must retain the first expiry. */
    const irr_time_us retransmit_receipt = send_msg_frame(&renew);
    TEST_ASSERT_TRUE(retransmit_receipt > first_receipt);
    TEST_ASSERT_EQUAL_INT64(accepted, pc.order.permit_expiry);

    /* An older sequence is stale and cannot extend or shorten the permit. */
    renew.u.pc_renew.renewal_seq = 0u;
    (void)send_msg_frame(&renew);
    TEST_ASSERT_EQUAL_INT64(accepted, pc.order.permit_expiry);

    /* A genuinely fresh sequence still extends the permit. */
    renew.u.pc_renew.renewal_seq = 2u;
    const irr_time_us fresh_receipt = send_msg_frame(&renew);
    TEST_ASSERT_EQUAL_INT64(fresh_receipt + 10000000,
                            pc.order.permit_expiry);
}


static void test_status_ack_reports_valid_operation_dose(void)
{
    irr_msg_t start;
    uint64_t operation_id = 0;
    uint8_t state = 0;

    memset(&start, 0, sizeof(start));
    start.type = IRR_MSG_PC_START;
    start.u.pc_start.operation_id = 42;
    start.u.pc_start.valve_index = 0;
    start.u.pc_start.volume_ul = 5000;
    start.u.pc_start.timeout_ms = 30000;
    start.u.pc_start.permit_ms = 30000;
    send_start_frame(&start);

    step_pc(3u, true, true, now_us + 2000000);

    TEST_ASSERT_TRUE(irr_master_send(&master, PC_ADDR, IRR_MSG_PC_STATUS));
    expected_type = IRR_MSG_PC_STATUS_ACK;
    drive_until(got_expected, 500);
    operation_id = got.u.pc_status_ack.operation_id;
    state = got.u.pc_status_ack.state;
    TEST_ASSERT_EQUAL_UINT64(42u, operation_id);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)IRR_PC_STATE_DELIVERING, state);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)IRR_VALIDITY_VALID,
                            got.u.pc_status_ack.dose_validity);
    TEST_ASSERT_EQUAL_UINT64(1500u, got.u.pc_status_ack.dose_ul);
}

static void test_status_ack_marks_unqualified_flow_unknown(void)
{
    irr_msg_t start;
    uint64_t operation_id = 0;
    uint8_t state = 0;

    memset(&start, 0, sizeof(start));
    start.type = IRR_MSG_PC_START;
    start.u.pc_start.operation_id = 42;
    start.u.pc_start.valve_index = 0;
    start.u.pc_start.volume_ul = 5000;
    start.u.pc_start.timeout_ms = 30000;
    start.u.pc_start.permit_ms = 30000;
    send_start_frame(&start);

    step_pc(3u, false, true, now_us + 2000000);

    TEST_ASSERT_TRUE(irr_master_send(&master, PC_ADDR, IRR_MSG_PC_STATUS));
    expected_type = IRR_MSG_PC_STATUS_ACK;
    drive_until(got_expected, 500);
    operation_id = got.u.pc_status_ack.operation_id;
    state = got.u.pc_status_ack.state;
    TEST_ASSERT_EQUAL_UINT64(42u, operation_id);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)IRR_PC_STATE_FAULT, state);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)IRR_VALIDITY_INVALID,
                            got.u.pc_status_ack.dose_validity);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN,
                             got.u.pc_status_ack.dose_ul);
}

static void test_status_ack_retains_valid_latched_dose(void)
{
    irr_msg_t start;
    const irr_time_us t0 = now_us;

    memset(&start, 0, sizeof(start));
    start.type = IRR_MSG_PC_START;
    start.u.pc_start.operation_id = 42;
    start.u.pc_start.valve_index = 0;
    start.u.pc_start.volume_ul = 5000;
    start.u.pc_start.timeout_ms = 30000;
    start.u.pc_start.permit_ms = 30000;
    send_start_frame(&start);

    step_pc(0u, true, true, t0 + 2000000);
    step_pc(10u, true, true, t0 + 2100000);
    step_pc(10u, true, false, t0 + 4000000);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_STOPPED, pc.state);
    TEST_ASSERT_TRUE(pc.dose_complete);

    TEST_ASSERT_TRUE(irr_master_send(&master, PC_ADDR, IRR_MSG_PC_STATUS));
    expected_type = IRR_MSG_PC_STATUS_ACK;
    drive_until(got_expected, 500);
    TEST_ASSERT_EQUAL_UINT64(42u, got.u.pc_status_ack.operation_id);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)IRR_PC_STATE_STOPPED,
                            got.u.pc_status_ack.state);
    TEST_ASSERT_EQUAL_UINT8(1, got.u.pc_status_ack.dose_complete);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)IRR_VALIDITY_VALID,
                            got.u.pc_status_ack.dose_validity);
    TEST_ASSERT_EQUAL_UINT64(5000u, got.u.pc_status_ack.dose_ul);

    /* A later unhealthy sample after terminal must not invalidate the latched
     * measurement. */
    step_pc(10u, false, false, t0 + 5000000);
    TEST_ASSERT_TRUE(irr_master_send(&master, PC_ADDR, IRR_MSG_PC_STATUS));
    expected_type = IRR_MSG_PC_STATUS_ACK;
    drive_until(got_expected, 500);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)IRR_VALIDITY_VALID,
                            got.u.pc_status_ack.dose_validity);
    TEST_ASSERT_EQUAL_UINT64(5000u, got.u.pc_status_ack.dose_ul);
}

static void test_status_ack_never_reports_fault_as_dose_complete(void)
{
    irr_msg_t start;
    const irr_time_us t0 = now_us;

    memset(&start, 0, sizeof(start));
    start.type = IRR_MSG_PC_START;
    start.u.pc_start.operation_id = 42;
    start.u.pc_start.valve_index = 0;
    start.u.pc_start.volume_ul = 5000;
    start.u.pc_start.timeout_ms = 30000;
    start.u.pc_start.permit_ms = 30000;
    send_start_frame(&start);

    step_pc(0u, true, true, t0 + 2000000);
    step_pc(10u, true, true, t0 + 2100000);
    step_pc(10u, true, false, t0 + 4000000);
    TEST_ASSERT_TRUE(pc.dose_complete);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_STOPPED, pc.state);

    /* A later latched fault leaves the core's completion flag set, but the
     * wire status must never combine fault with dose_complete. */
    step_pc_wet(t0 + 5000000);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_FAULT, pc.state);
    TEST_ASSERT_TRUE(pc.dose_complete);

    TEST_ASSERT_TRUE(irr_master_send(&master, PC_ADDR, IRR_MSG_PC_STATUS));
    expected_type = IRR_MSG_PC_STATUS_ACK;
    drive_until(got_expected, 500);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)IRR_PC_STATE_FAULT,
                            got.u.pc_status_ack.state);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)IRR_PC_FAULT_WET,
                            got.u.pc_status_ack.fault);
    TEST_ASSERT_EQUAL_UINT8(0, got.u.pc_status_ack.dose_complete);
    TEST_ASSERT_EQUAL_UINT64(42u, got.u.pc_status_ack.operation_id);
}

static void send_status_poll_token(uint16_t *session, uint16_t *seq)
{
    irr_msg_t msg;

    memset(&msg, 0, sizeof(msg));
    msg.type = IRR_MSG_PC_STATUS;
    TEST_ASSERT_TRUE(
        irr_master_send_msg_token(&master, PC_ADDR, &msg, session, seq));
}

static void test_poll_scheduler_requires_exact_operation_and_token(void)
{
    irr_msg_t start;
    irr_pc_status_poll_t poll;
    uint16_t first_session = 0;
    uint16_t first_seq = 0;
    uint16_t second_session = 0;
    uint16_t second_seq = 0;

    memset(&start, 0, sizeof(start));
    start.type = IRR_MSG_PC_START;
    start.u.pc_start.operation_id = 42u;
    start.u.pc_start.valve_index = 0;
    start.u.pc_start.volume_ul = 5000u;
    start.u.pc_start.timeout_ms = 30000;
    start.u.pc_start.permit_ms = 5000;
    send_start_frame(&start);

    irr_pc_status_poll_init(&poll, 1000000, 500000);
    irr_pc_status_poll_track(&poll, 42u, now_us);
    TEST_ASSERT_TRUE(irr_pc_status_poll_due(&poll, now_us));
    send_status_poll_token(&first_session, &first_seq);
    irr_pc_status_poll_note_sent(&poll, first_session, first_seq, now_us);
    expected_type = IRR_MSG_PC_STATUS_ACK;
    drive_until(got_expected, 500);
    TEST_ASSERT_EQUAL_UINT64(42u, got.u.pc_status_ack.operation_id);
    TEST_ASSERT_EQUAL_UINT16(first_session, got_meta.session);
    TEST_ASSERT_EQUAL_UINT16(first_seq, got_meta.seq);
    TEST_ASSERT_EQUAL_INT(
        IRR_PC_STATUS_RX_ACCEPTED,
        irr_pc_status_poll_note_status(&poll,
                                       got.u.pc_status_ack.operation_id,
                                       got_meta.session, got_meta.seq, now_us));

    /* A duplicate ACK for the same operation is not a fresh poll response. */
    TEST_ASSERT_EQUAL_INT(
        IRR_PC_STATUS_RX_NOT_POLLED,
        irr_pc_status_poll_note_status(&poll,
                                       got.u.pc_status_ack.operation_id,
                                       got_meta.session, got_meta.seq, now_us));

    /* A newer poll for the same operation must not be satisfied by the older
     * ACK token. */
    now_us += 1000000;
    TEST_ASSERT_TRUE(irr_pc_status_poll_due(&poll, now_us));
    send_status_poll_token(&second_session, &second_seq);
    irr_pc_status_poll_note_sent(&poll, second_session, second_seq, now_us);
    TEST_ASSERT_EQUAL_INT(
        IRR_PC_STATUS_RX_TOKEN_MISMATCH,
        irr_pc_status_poll_note_status(&poll, 42u, first_session, first_seq,
                                       now_us));
    TEST_ASSERT_TRUE(poll.awaiting);
    drive_until(got_expected, 500);
    TEST_ASSERT_EQUAL_UINT16(second_session, got_meta.session);
    TEST_ASSERT_EQUAL_UINT16(second_seq, got_meta.seq);
    TEST_ASSERT_EQUAL_INT(
        IRR_PC_STATUS_RX_ACCEPTED,
        irr_pc_status_poll_note_status(&poll,
                                       got.u.pc_status_ack.operation_id,
                                       got_meta.session, got_meta.seq, now_us));

    /* The PC still reports operation 42, which must not satisfy a poll for a
     * different operation even with a matching frame token. */
    now_us += 1000000;
    irr_pc_status_poll_track(&poll, 43u, now_us);
    TEST_ASSERT_TRUE(irr_pc_status_poll_due(&poll, now_us));
    send_status_poll_token(&first_session, &first_seq);
    irr_pc_status_poll_note_sent(&poll, first_session, first_seq, now_us);
    drive_until(got_expected, 500);
    TEST_ASSERT_EQUAL_INT(
        IRR_PC_STATUS_RX_MISMATCH,
        irr_pc_status_poll_note_status(&poll,
                                       got.u.pc_status_ack.operation_id,
                                       got_meta.session, got_meta.seq, now_us));
    TEST_ASSERT_FALSE(poll.have_response);
}

static void assert_command_result(const irr_msg_t *out, irr_msg_type_t command,
                                  uint64_t operation_id, uint8_t result)
{
    TEST_ASSERT_EQUAL_INT(IRR_MSG_COMMAND_RESULT, out->type);
    TEST_ASSERT_EQUAL_UINT8(command, out->u.command_result.command);
    TEST_ASSERT_EQUAL_UINT64(operation_id, out->u.command_result.operation_id);
    TEST_ASSERT_EQUAL_UINT8(result, out->u.command_result.result);
}

static void test_wire_zero_ids_refused_without_legacy_fallback(void)
{
    irr_msg_t msg = {0}, out = {0};
    msg.type = IRR_MSG_PC_START;
    msg.u.pc_start.volume_ul = 5000;
    msg.u.pc_start.timeout_ms = 10000;
    msg.u.pc_start.permit_ms = 10000;
    TEST_ASSERT_TRUE(irr_pc_node_apply(&pc_ctx, &msg, &out, 0));
    assert_command_result(&out, msg.type, 0, IRR_COMMAND_RESULT_INVALID);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_IDLE, pc.state);
    TEST_ASSERT_FALSE(pc.order_active);

    /* The direct local legacy helper remains available; wire zero must not
     * stop or renew even that local operation. */
    irr_pc_order_t order = {0};
    order.volume_ul = 5000;
    order.deadline = 10000000;
    order.permit_expiry = 5000000;
    TEST_ASSERT_TRUE(irr_pc_start(&pc, &order, 0));
    msg.type = IRR_MSG_PC_STOP;
    msg.u.pc_stop.operation_id = 0;
    TEST_ASSERT_TRUE(irr_pc_node_apply(&pc_ctx, &msg, &out, 100));
    assert_command_result(&out, msg.type, 0, IRR_COMMAND_RESULT_INVALID);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_PRIMING, pc.state);
    msg.type = IRR_MSG_PC_RENEW;
    msg.u.pc_renew.operation_id = 0;
    msg.u.pc_renew.renewal_seq = 1;
    msg.u.pc_renew.permit_ms = 10000;
    TEST_ASSERT_TRUE(irr_pc_node_apply(&pc_ctx, &msg, &out, 100));
    assert_command_result(&out, msg.type, 0, IRR_COMMAND_RESULT_INVALID);
    TEST_ASSERT_EQUAL_INT64(5000000, pc.order.permit_expiry);
}

static void test_pc_command_acceptance_refusal_and_protective_stop(void)
{
    irr_msg_t msg = {0}, out = {0};
    msg.type = IRR_MSG_PC_START;
    msg.u.pc_start.operation_id = 42;
    msg.u.pc_start.volume_ul = 5000;
    msg.u.pc_start.timeout_ms = 10000;
    msg.u.pc_start.permit_ms = 10000;
    TEST_ASSERT_TRUE(irr_pc_node_apply(&pc_ctx, &msg, &out, 0));
    assert_command_result(&out, msg.type, 42, IRR_COMMAND_RESULT_APPLIED);
    TEST_ASSERT_FALSE(pc.stop_verified);
    TEST_ASSERT_FALSE(pc.dose_complete);
    TEST_ASSERT_TRUE(irr_pc_node_apply(&pc_ctx, &msg, &out, 100));
    assert_command_result(&out, msg.type, 42, IRR_COMMAND_RESULT_APPLIED);
    TEST_ASSERT_EQUAL_INT64(0, pc.prime_started_us);
    msg.u.pc_start.operation_id = 43;
    TEST_ASSERT_TRUE(irr_pc_node_apply(&pc_ctx, &msg, &out, 100));
    assert_command_result(&out, msg.type, 43, IRR_COMMAND_RESULT_CONFLICT);
    msg.type = IRR_MSG_PC_STOP;
    msg.u.pc_stop.operation_id = 43;
    TEST_ASSERT_TRUE(irr_pc_node_apply(&pc_ctx, &msg, &out, 100));
    assert_command_result(&out, msg.type, 43, IRR_COMMAND_RESULT_CONFLICT);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_PRIMING, pc.state);
    msg.type = IRR_MSG_STOP_ALL;
    TEST_ASSERT_TRUE(irr_pc_node_apply(&pc_ctx, &msg, &out, 200));
    assert_command_result(&out, msg.type, 42, IRR_COMMAND_RESULT_APPLIED);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_COASTING, pc.state);
    TEST_ASSERT_FALSE(pc.stop_verified); /* ACK is not no-flow proof. */
    TEST_ASSERT_TRUE(irr_pc_node_apply(&pc_ctx, &msg, &out, 300));
    TEST_ASSERT_EQUAL_INT64(200, pc.coast_started_us);
    step_pc(0, true, false, 200 + pc.cfg.coast_us);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_STOPPED, pc.state);
    TEST_ASSERT_FALSE(pc.order_active);
    TEST_ASSERT_FALSE(pc.dose_complete);
    msg.type = IRR_MSG_PC_RENEW;
    msg.u.pc_renew.operation_id = 42;
    msg.u.pc_renew.renewal_seq = 1;
    msg.u.pc_renew.permit_ms = 1000;
    TEST_ASSERT_TRUE(irr_pc_node_apply(&pc_ctx, &msg, &out, 200 + pc.cfg.coast_us));
    assert_command_result(&out, msg.type, 42, IRR_COMMAND_RESULT_CONFLICT);
}

static void test_pc_invalid_wire_start_never_enters_core(void)
{
    irr_msg_t msg = {0}, out = {0};
    msg.type = IRR_MSG_PC_START;
    msg.u.pc_start.operation_id = 42;
    msg.u.pc_start.volume_ul = 5000;
    msg.u.pc_start.timeout_ms = 10000;
    msg.u.pc_start.permit_ms = 10000;
    pc.cfg.ul_per_pulse = 0;
    TEST_ASSERT_TRUE(irr_pc_node_apply(&pc_ctx, &msg, &out, 0));
    assert_command_result(&out, msg.type, 42, IRR_COMMAND_RESULT_INVALID);
    TEST_ASSERT_FALSE(pc.order_active);
    pc.cfg.ul_per_pulse = 500;
    TEST_ASSERT_TRUE(irr_pc_node_apply(&pc_ctx, &msg, &out, IRR_TIME_NEVER - 1));
    assert_command_result(&out, msg.type, 42, IRR_COMMAND_RESULT_INVALID);
    TEST_ASSERT_FALSE(pc.order_active);
    TEST_ASSERT_TRUE(irr_pc_node_apply(&pc_ctx, &msg, &out, -1));
    assert_command_result(&out, msg.type, 42, IRR_COMMAND_RESULT_INVALID);
    TEST_ASSERT_FALSE(pc.order_active);
}

static void test_pc_faulted_stop_all_does_not_recover(void)
{
    step_pc_wet(0);
    irr_msg_t msg = {0}, out = {0};
    msg.type = IRR_MSG_STOP_ALL;
    TEST_ASSERT_TRUE(irr_pc_node_apply(&pc_ctx, &msg, &out, 100));
    assert_command_result(&out, msg.type, 0, IRR_COMMAND_RESULT_APPLIED);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_FAULT, pc.state);
    TEST_ASSERT_EQUAL_INT(IRR_PC_FAULT_WET, pc.fault);
    TEST_ASSERT_TRUE(pc.hazard_latched);
    msg.type = IRR_MSG_PC_START;
    msg.u.pc_start.operation_id = 42;
    msg.u.pc_start.volume_ul = 5000;
    msg.u.pc_start.timeout_ms = 10000;
    msg.u.pc_start.permit_ms = 10000;
    TEST_ASSERT_TRUE(irr_pc_node_apply(&pc_ctx, &msg, &out, 200));
    assert_command_result(&out, msg.type, 42, IRR_COMMAND_RESULT_FAULT);
    TEST_ASSERT_FALSE(pc.order_active);
    msg.u.pc_start.valve_index = IRR_PC_VALVE_INDEX_MAX + 1;
    TEST_ASSERT_TRUE(irr_pc_node_apply(&pc_ctx, &msg, &out, 200));
    assert_command_result(&out, msg.type, 42, IRR_COMMAND_RESULT_INVALID);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_hello_ack_role_pc);
    RUN_TEST(test_wire_zero_ids_refused_without_legacy_fallback);
    RUN_TEST(test_pc_command_acceptance_refusal_and_protective_stop);
    RUN_TEST(test_pc_faulted_stop_all_does_not_recover);
    RUN_TEST(test_pc_invalid_wire_start_never_enters_core);
    RUN_TEST(test_start_status_stop);
    RUN_TEST(test_status_ack_carries_active_operation_id);
    RUN_TEST(test_status_ack_reports_valid_operation_dose);
    RUN_TEST(test_status_ack_marks_unqualified_flow_unknown);
    RUN_TEST(test_status_ack_retains_valid_latched_dose);
    RUN_TEST(test_status_ack_never_reports_fault_as_dose_complete);
    RUN_TEST(test_wire_replay_preserves_receipt_deadlines);
    RUN_TEST(test_pc_stop_is_operation_scoped);
    RUN_TEST(test_pc_renew_is_operation_scoped_and_relative);
    RUN_TEST(test_pc_duplicate_and_stale_renewal_fenced);
    RUN_TEST(test_poll_scheduler_requires_exact_operation_and_token);
    return UNITY_END();
}
