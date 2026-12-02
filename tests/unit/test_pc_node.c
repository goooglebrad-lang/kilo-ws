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

    irr_pc_node_init(&pc_ctx, &pc, 0x00000A0Au);

    irr_bus_byte_link_init(&node_link, &node_link_ctx, &bus, PC_ADDR);
    irr_node_init(&node, &node_link, PC_ADDR, irr_pc_node_apply, &pc_ctx);
    irr_node_set_apply_from(&node, irr_pc_node_apply_from);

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

static irr_pc_outputs_t step_pc(uint64_t pulses, bool flow_ok, bool flowing,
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
    return out;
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

    /* Both requests would clamp identically; intent must still match exactly. */
    irr_pc_t accepted = pc;
    renew.u.pc_renew.permit_ms = 30001;
    (void)send_msg_frame(&renew);
    TEST_ASSERT_EQUAL_UINT8(IRR_COMMAND_RESULT_CONFLICT, got.u.command_result.result);
    TEST_ASSERT_EQUAL_MEMORY(&accepted, &pc, sizeof(pc));

    /* Changed duration under the same sequence conflicts, not a new grant. */
    renew.u.pc_renew.permit_ms = 1000;
    (void)send_msg_frame(&renew);
    TEST_ASSERT_EQUAL_UINT8(IRR_COMMAND_RESULT_CONFLICT, got.u.command_result.result);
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
    TEST_ASSERT_EQUAL_UINT8(IRR_COMMAND_RESULT_INVALID, got.u.command_result.result);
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
    assert_command_result(&out, msg.type, 42, IRR_COMMAND_RESULT_DUPLICATE);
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

static void test_reordered_stop_fences_start_without_fabricating_completion(void)
{
    irr_msg_t msg = {0};
    msg.type = IRR_MSG_PC_STOP;
    msg.u.pc_stop.operation_id = 42;
    (void)send_msg_frame(&msg);
    assert_command_result(&got, msg.type, 42, IRR_COMMAND_RESULT_APPLIED);
    TEST_ASSERT_EQUAL_UINT64(42, pc.last_operation_id);
    TEST_ASSERT_EQUAL_UINT64(0, pc.active_operation_id);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_IDLE, pc.state);
    TEST_ASSERT_FALSE(pc.order_active);
    TEST_ASSERT_FALSE(pc.stop_verified);
    TEST_ASSERT_FALSE(pc.dose_complete);
    irr_pc_t fenced = pc;
    (void)send_msg_frame(&msg);
    assert_command_result(&got, msg.type, 42, IRR_COMMAND_RESULT_DUPLICATE);
    TEST_ASSERT_EQUAL_MEMORY(&fenced, &pc, sizeof(pc));
    msg.u.pc_stop.operation_id = 41;
    (void)send_msg_frame(&msg);
    assert_command_result(&got, msg.type, 41, IRR_COMMAND_RESULT_CONFLICT);
    TEST_ASSERT_EQUAL_MEMORY(&fenced, &pc, sizeof(pc));

    msg.type = IRR_MSG_PC_START;
    msg.u.pc_start.operation_id = 42;
    msg.u.pc_start.volume_ul = 5000;
    msg.u.pc_start.timeout_ms = 10000;
    msg.u.pc_start.permit_ms = 1000;
    send_start_frame(&msg);
    assert_command_result(&got, msg.type, 42, IRR_COMMAND_RESULT_CONFLICT);
    TEST_ASSERT_EQUAL_MEMORY(&fenced, &pc, sizeof(pc));
    TEST_ASSERT_TRUE(irr_pc_reset(&pc, now_us));
    send_start_frame(&msg);
    TEST_ASSERT_EQUAL_UINT8(IRR_COMMAND_RESULT_CONFLICT, got.u.command_result.result);
    msg.u.pc_start.operation_id = 43;
    send_start_frame(&msg);
    assert_command_result(&got, msg.type, 43, IRR_COMMAND_RESULT_APPLIED);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_PRIMING, pc.state);
    irr_pc_t active = pc;
    msg.type = IRR_MSG_PC_STOP;
    for (uint64_t id = 42; id <= 44; id += 2) {
        msg.u.pc_stop.operation_id = id;
        (void)send_msg_frame(&msg);
        assert_command_result(&got, msg.type, id, id == 42 ?
            IRR_COMMAND_RESULT_DUPLICATE : IRR_COMMAND_RESULT_CONFLICT);
        TEST_ASSERT_EQUAL_MEMORY(&active, &pc, sizeof(pc));
    }
}

static void test_idle_stop_fence_preserves_fault_and_uncertain_terminal(void)
{
    irr_pc_t before = pc;
    TEST_ASSERT_FALSE(irr_pc_stop_op(&pc, 0, 0));
    TEST_ASSERT_FALSE(irr_pc_stop_op(&pc, 42, -1));
    TEST_ASSERT_FALSE(irr_pc_stop_op(&pc, 42, IRR_TIME_NEVER));
    TEST_ASSERT_EQUAL_MEMORY(&before, &pc, sizeof(pc));
    step_pc_wet(0);
    before = pc;
    TEST_ASSERT_FALSE(irr_pc_stop_op(&pc, 42, 100));
    TEST_ASSERT_EQUAL_MEMORY(&before, &pc, sizeof(pc));
    irr_pc_init(&pc, NULL);
    TEST_ASSERT_TRUE(irr_pc_stop_op(&pc, UINT64_MAX, 0));
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_OFF, pc.state);
    TEST_ASSERT_EQUAL_UINT64(UINT64_MAX, pc.last_operation_id);
    TEST_ASSERT_TRUE(irr_pc_reset(&pc, 0));
    TEST_ASSERT_EQUAL_UINT64(UINT64_MAX, pc.last_operation_id);
    irr_pc_init(&pc, NULL);
    pc.state = IRR_PC_STATE_STOPPED;
    before = pc;
    TEST_ASSERT_FALSE(irr_pc_stop_op(&pc, 42, 100));
    TEST_ASSERT_EQUAL_MEMORY(&before, &pc, sizeof(pc));
    pc.state = IRR_PC_STATE_IDLE;
    pc.resource_locked = true;
    before = pc;
    TEST_ASSERT_FALSE(irr_pc_stop_op(&pc, 42, 100));
    TEST_ASSERT_EQUAL_MEMORY(&before, &pc, sizeof(pc));
}

static void test_wire_start_retry_requires_original_intent_even_after_renewal(void)
{
    irr_msg_t start = {0};
    start.type = IRR_MSG_PC_START;
    start.u.pc_start.operation_id = 42;
    start.u.pc_start.valve_index = 1;
    start.u.pc_start.volume_ul = 100000;
    start.u.pc_start.timeout_ms = 30000;
    start.u.pc_start.permit_ms = 5000;
    now_us = 700000000;
    send_start_frame(&start);
    irr_pc_t accepted = pc;
    for (unsigned field = 0; field < 4; ++field) {
        irr_msg_t changed = start;
        if (field == 0) changed.u.pc_start.valve_index++;
        if (field == 1) changed.u.pc_start.volume_ul += 500;
        if (field == 2) changed.u.pc_start.timeout_ms++;
        if (field == 3) changed.u.pc_start.permit_ms++;
        send_start_frame(&changed);
        assert_command_result(&got, changed.type, 42, IRR_COMMAND_RESULT_CONFLICT);
        TEST_ASSERT_EQUAL_MEMORY(&accepted, &pc, sizeof(pc));
    }
    send_start_frame(&start);
    assert_command_result(&got, start.type, 42, IRR_COMMAND_RESULT_DUPLICATE);
    TEST_ASSERT_EQUAL_MEMORY(&accepted, &pc, sizeof(pc));
    irr_msg_t renew = {0};
    renew.type = IRR_MSG_PC_RENEW;
    renew.u.pc_renew.operation_id = 42;
    renew.u.pc_renew.renewal_seq = 1;
    renew.u.pc_renew.permit_ms = 20000;
    (void)send_msg_frame(&renew);
    TEST_ASSERT_EQUAL_UINT8(IRR_COMMAND_RESULT_APPLIED, got.u.command_result.result);
    accepted = pc;
    now_us += 6000000; /* Original permit is past, current renewed permit is not. */
    send_start_frame(&start);
    assert_command_result(&got, start.type, 42, IRR_COMMAND_RESULT_DUPLICATE);
    TEST_ASSERT_EQUAL_MEMORY(&accepted, &pc, sizeof(pc));
}

static void test_core_start_retry_cannot_change_absolute_order(void)
{
    irr_pc_order_t order = {0};
    order.volume_ul = 100000;
    order.deadline = 30000000;
    order.permit_expiry = 5000000;
    TEST_ASSERT_TRUE(irr_pc_start_op(&pc, &order, 42, 0));
    irr_pc_t accepted = pc;
    for (unsigned field = 0; field < 4; ++field) {
        irr_pc_order_t changed = order;
        if (field == 0) changed.valve_index++;
        if (field == 1) changed.volume_ul += 500;
        if (field == 2) changed.deadline++;
        if (field == 3) changed.permit_expiry++;
        TEST_ASSERT_FALSE(irr_pc_start_op(&pc, &changed, 42, 1000));
        TEST_ASSERT_EQUAL_MEMORY(&accepted, &pc, sizeof(pc));
    }
    TEST_ASSERT_TRUE(irr_pc_renew_op(&pc, 42, 1, 10000000, 1000));
    accepted = pc;
    TEST_ASSERT_TRUE(irr_pc_start_op(&pc, &order, 42, 2000));
    TEST_ASSERT_EQUAL_MEMORY(&accepted, &pc, sizeof(pc));
    order.permit_expiry = pc.order.permit_expiry;
    TEST_ASSERT_FALSE(irr_pc_start_op(&pc, &order, 42, 2000));
    TEST_ASSERT_EQUAL_MEMORY(&accepted, &pc, sizeof(pc));
}

static void test_wire_renewal_retry_requires_same_duration(void)
{
    irr_msg_t msg = {0};
    msg.type = IRR_MSG_PC_START;
    msg.u.pc_start.operation_id = 42;
    msg.u.pc_start.volume_ul = 100000;
    msg.u.pc_start.timeout_ms = 30000;
    msg.u.pc_start.permit_ms = 5000;
    send_start_frame(&msg);
    msg.type = IRR_MSG_PC_RENEW;
    msg.u.pc_renew.operation_id = 42;
    msg.u.pc_renew.permit_ms = 10000;
    irr_pc_t before = pc;
    (void)send_msg_frame(&msg);
    assert_command_result(&got, msg.type, 42, IRR_COMMAND_RESULT_INVALID);
    TEST_ASSERT_EQUAL_MEMORY(&before, &pc, sizeof(pc));
    msg.u.pc_renew.renewal_seq = 1;
    (void)send_msg_frame(&msg);
    TEST_ASSERT_EQUAL_UINT8(IRR_COMMAND_RESULT_APPLIED, got.u.command_result.result);
    irr_pc_t accepted = pc;
    for (unsigned permit = 5000; permit <= 15000; permit += 10000) {
        msg.u.pc_renew.permit_ms = permit;
        (void)send_msg_frame(&msg);
        assert_command_result(&got, msg.type, 42, IRR_COMMAND_RESULT_CONFLICT);
        TEST_ASSERT_EQUAL_MEMORY(&accepted, &pc, sizeof(pc));
    }
    msg.u.pc_renew.permit_ms = 10000;
    (void)send_msg_frame(&msg);
    assert_command_result(&got, msg.type, 42, IRR_COMMAND_RESULT_DUPLICATE);
    TEST_ASSERT_EQUAL_MEMORY(&accepted, &pc, sizeof(pc));
}

static void test_renewal_sequences_are_nonzero_and_never_wrap(void)
{
    irr_pc_order_t order = {0};
    order.volume_ul = 100000;
    order.deadline = 30000000;
    order.permit_expiry = 5000000;
    TEST_ASSERT_TRUE(irr_pc_start_op(&pc, &order, 42, 0));
    irr_pc_t accepted = pc;
    TEST_ASSERT_FALSE(irr_pc_renew_op(&pc, 42, 0, 10000000, 1000));
    TEST_ASSERT_EQUAL_MEMORY(&accepted, &pc, sizeof(pc));
    TEST_ASSERT_TRUE(irr_pc_renew_op(&pc, 42, 1, 10000000, 1000));
    TEST_ASSERT_TRUE(irr_pc_renew_op(&pc, 42, UINT32_MAX, 10000000, 2000));
    accepted = pc;
    TEST_ASSERT_TRUE(irr_pc_renew_op(&pc, 42, UINT32_MAX, 10000000, 3000));
    TEST_ASSERT_FALSE(irr_pc_renew_op(&pc, 42, 1, 10000000, 3000));
    TEST_ASSERT_FALSE(irr_pc_renew_op(&pc, 42, 0, 10000000, 3000));
    TEST_ASSERT_FALSE(irr_pc_renew(&pc, 10000000, 3000));
    TEST_ASSERT_EQUAL_MEMORY(&accepted, &pc, sizeof(pc));
}

static void test_duplicate_renewal_does_not_bypass_expiry_or_real_fault(void)
{
    irr_pc_order_t order = {0};
    order.volume_ul = 100000;
    order.deadline = 30000000;
    order.permit_expiry = 5000000;
    TEST_ASSERT_TRUE(irr_pc_start_op(&pc, &order, 42, 0));
    TEST_ASSERT_TRUE(irr_pc_renew_op(&pc, 42, 1, 10000000, 1000));
    const irr_time_us expiry = pc.order.permit_expiry;
    irr_pc_t before = pc;
    TEST_ASSERT_FALSE(irr_pc_renew_op(&pc, 42, 1, 10000000, expiry));
    TEST_ASSERT_EQUAL_MEMORY(&before, &pc, sizeof(pc));
    step_pc_wet(expiry);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_FAULT, pc.state);
    before = pc;
    TEST_ASSERT_FALSE(irr_pc_renew_op(&pc, 42, 1, 10000000, expiry + 1));
    TEST_ASSERT_EQUAL_MEMORY(&before, &pc, sizeof(pc));
}

static void test_idle_cancellation_preserves_completed_meter_evidence(void)
{
    irr_pc_order_t order = {0};
    order.volume_ul = 5000;
    order.deadline = 30000000;
    order.permit_expiry = 30000000;
    TEST_ASSERT_TRUE(irr_pc_start_op(&pc, &order, 42, 0));
    TEST_ASSERT_TRUE(irr_pc_renew_op(&pc, 42, 1, 30000000, 1000));
    step_pc(0, true, true, 2000000);
    step_pc(10, true, true, 2100000);
    step_pc(10, true, false, 4100000);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_STOPPED, pc.state);
    TEST_ASSERT_TRUE(pc.stop_verified);
    TEST_ASSERT_TRUE(pc.dose_complete);
    uint64_t measured;
    TEST_ASSERT_EQUAL_INT(IRR_VALIDITY_VALID, irr_pc_measured_dose(&pc, &measured));
    TEST_ASSERT_EQUAL_UINT64(5000, measured);
    irr_pc_t before = pc;
    TEST_ASSERT_FALSE(irr_pc_renew_op(&pc, 42, 1, 30000000, 4110000));
    TEST_ASSERT_EQUAL_MEMORY(&before, &pc, sizeof(pc));
    TEST_ASSERT_TRUE(irr_pc_reset(&pc, 4120000));
    before = pc;
    before.last_operation_id = 43;
    now_us = 4130000;
    irr_msg_t stop = {0};
    stop.type = IRR_MSG_PC_STOP;
    stop.u.pc_stop.operation_id = 43;
    (void)send_msg_frame(&stop);
    assert_command_result(&got, stop.type, 43, IRR_COMMAND_RESULT_APPLIED);
    TEST_ASSERT_EQUAL_MEMORY(&before, &pc, sizeof(pc));
    TEST_ASSERT_EQUAL_INT(IRR_VALIDITY_VALID, irr_pc_measured_dose(&pc, &measured));
    TEST_ASSERT_EQUAL_UINT64(5000, measured);
    TEST_ASSERT_EQUAL_UINT64(0, pc.active_operation_id);
    TEST_ASSERT_FALSE(pc.stop_verified);
    TEST_ASSERT_FALSE(pc.dose_complete);
}

static void test_invalid_volume_core_and_wire_never_mutate(void)
{
    const uint64_t invalid_volumes[] = {0, IRR_OPERATION_VOLUME_UNKNOWN};
    irr_pc_order_t order = {0, 5000, 30000000, 30000000};
    pc.cfg.dose_guard_min_pulses = 0;
    for (unsigned active = 0; active < 2; ++active) {
        if (active) TEST_ASSERT_TRUE(irr_pc_start_op(&pc, &order, 42, 0));
        for (unsigned i = 0; i < 2; ++i) {
            irr_pc_t before = pc;
            irr_pc_order_t invalid = order;
            invalid.volume_ul = invalid_volumes[i];
            TEST_ASSERT_FALSE(irr_pc_start(&pc, &invalid, 100));
            TEST_ASSERT_FALSE(irr_pc_start_op(&pc, &invalid, 42, 100));
            TEST_ASSERT_EQUAL_MEMORY(&before, &pc, sizeof(pc));
            irr_msg_t msg = {0};
            msg.type = IRR_MSG_PC_START;
            msg.u.pc_start.operation_id = 42;
            msg.u.pc_start.volume_ul = invalid_volumes[i];
            msg.u.pc_start.timeout_ms = 30000;
            msg.u.pc_start.permit_ms = 30000;
            send_start_frame(&msg);
            assert_command_result(&got, msg.type, 42, IRR_COMMAND_RESULT_INVALID);
            TEST_ASSERT_EQUAL_MEMORY(&before, &pc, sizeof(pc));
        }
    }
}

static void test_largest_known_finite_doses_complete_and_replay(void)
{
    const uint32_t scales[] = {1, 2, 500, UINT32_MAX};
    for (unsigned i = 0; i < sizeof(scales) / sizeof(scales[0]); ++i) {
        irr_pc_init(&pc, NULL);
        irr_pc_node_init(&pc_ctx, &pc, 0x00000A0Au);
        pc.cfg.ul_per_pulse = scales[i];
        const uint64_t pulses = (UINT64_MAX - 1) / scales[i];
        const uint64_t finite = pulses * scales[i];
        irr_msg_t msg = {0};
        msg.type = IRR_MSG_PC_START;
        msg.u.pc_start.operation_id = 42;
        msg.u.pc_start.volume_ul = finite;
        msg.u.pc_start.timeout_ms = 30000;
        msg.u.pc_start.permit_ms = 30000;
        send_start_frame(&msg);
        TEST_ASSERT_EQUAL_UINT8(IRR_COMMAND_RESULT_APPLIED, got.u.command_result.result);
        irr_pc_t accepted = pc;
        send_start_frame(&msg);
        TEST_ASSERT_EQUAL_MEMORY(&accepted, &pc, sizeof(pc));
        const irr_time_us t0 = pc.start_received_us;
        step_pc(0, true, true, t0 + 2000000);
        irr_pc_outputs_t out = step_pc(pulses, true, true, t0 + 2100000);
        TEST_ASSERT_EQUAL_UINT64(finite, out.dose_ul);
        TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_COASTING, pc.state);
        out = step_pc(pulses, true, false, t0 + 4000000);
        TEST_ASSERT_TRUE(out.dose_complete);
        TEST_ASSERT_TRUE(pc.dose_complete);
        uint64_t measured = 0;
        TEST_ASSERT_EQUAL_INT(IRR_VALIDITY_VALID, irr_pc_measured_dose(&pc, &measured));
        TEST_ASSERT_EQUAL_UINT64(finite, measured);
        poll_status(NULL, NULL);
        TEST_ASSERT_EQUAL_UINT8(1, got.u.pc_status_ack.dose_complete);
        TEST_ASSERT_EQUAL_UINT64(finite, got.u.pc_status_ack.dose_ul);
    }
}

static void test_volume_saturation_faults_without_fake_completion(void)
{
    const uint32_t scales[] = {1, 3, 500};
    for (unsigned phase = 0; phase < 3; ++phase) {
        for (unsigned i = 0; i < sizeof(scales) / sizeof(scales[0]); ++i) {
            irr_pc_init(&pc, NULL);
            pc.cfg.ul_per_pulse = scales[i];
            irr_pc_order_t order = {0, 5000, 30000000, 30000000};
            TEST_ASSERT_TRUE(irr_pc_start_op(&pc, &order, 42, 0));
            if (phase != 0) step_pc(0, true, true, 2000000);
            if (phase == 2) TEST_ASSERT_TRUE(irr_pc_stop_op(&pc, 42, 2100000));
            const uint64_t pulses = UINT64_MAX / scales[i] + (i == 2 ? 1 : 0);
            irr_pc_outputs_t out = step_pc(pulses, true, phase != 2, 4000000);
            TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_FAULT, pc.state);
            TEST_ASSERT_EQUAL_INT(IRR_PC_FAULT_SENSOR, pc.fault);
            TEST_ASSERT_FALSE(pc.dose_complete);
            TEST_ASSERT_FALSE(out.dose_complete);
            TEST_ASSERT_FALSE(out.pump_on);
            TEST_ASSERT_FALSE(out.valve_open);
            TEST_ASSERT_TRUE(pc.dose_latched);
            uint64_t measured = 0;
            TEST_ASSERT_EQUAL_INT(IRR_VALIDITY_INVALID, irr_pc_measured_dose(&pc, &measured));
            TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN, measured);
            step_pc(pulses, true, false, 5000000);
            poll_status(NULL, NULL);
            TEST_ASSERT_EQUAL_UINT8(IRR_VALIDITY_INVALID, got.u.pc_status_ack.dose_validity);
            TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN, got.u.pc_status_ack.dose_ul);
            TEST_ASSERT_EQUAL_UINT8(0, got.u.pc_status_ack.dose_complete);
            order.deadline = order.permit_expiry = 60000000;
            TEST_ASSERT_FALSE(irr_pc_start_op(&pc, &order, 43, 5000001));
        }
    }
}

static void test_getter_rejects_active_and_latched_sentinel_products(void)
{
    irr_pc_order_t order = {0, 5000, 30000000, 30000000};
    TEST_ASSERT_TRUE(irr_pc_start_op(&pc, &order, 42, 0));
    pc.flow_validity = IRR_VALIDITY_VALID;
    pc.lifetime_pulses = UINT64_MAX;
    uint64_t measured = 0;
    TEST_ASSERT_EQUAL_INT(IRR_VALIDITY_INVALID, irr_pc_measured_dose(&pc, &measured));
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN, measured);
    pc.order_active = false;
    pc.dose_latched = true;
    pc.dose_pulses_latched = UINT64_MAX;
    pc.dose_complete = true; /* Inconsistent legacy evidence is not trusted on wire. */
    TEST_ASSERT_EQUAL_INT(IRR_VALIDITY_INVALID, irr_pc_measured_dose(&pc, &measured));
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN, measured);
    poll_status(NULL, NULL);
    TEST_ASSERT_EQUAL_UINT8(IRR_VALIDITY_INVALID, got.u.pc_status_ack.dose_validity);
    TEST_ASSERT_EQUAL_UINT8(0, got.u.pc_status_ack.dose_complete);
}

static void test_pulse_accumulator_overflow_is_sticky_not_finite_completion(void)
{
    pc.cfg.ul_per_pulse = 1;
    pc.lifetime_pulses = UINT64_MAX - 10;
    irr_pc_order_t order = {0, 5, 30000000, 30000000};
    TEST_ASSERT_TRUE(irr_pc_start_op(&pc, &order, 42, 0));
    step_pc(0, true, true, 2000000);
    /* Saturated subtraction would report a plausible finite dose of 10. */
    irr_pc_outputs_t out = step_pc(11, true, true, 2100000);
    TEST_ASSERT_EQUAL_UINT64(10, out.dose_ul);
    TEST_ASSERT_TRUE(pc.lifetime_pulses_overflow);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_FAULT, pc.state);
    TEST_ASSERT_FALSE(pc.dose_complete);
    TEST_ASSERT_FALSE(out.dose_complete);
    uint64_t measured = 0;
    TEST_ASSERT_EQUAL_INT(IRR_VALIDITY_INVALID, irr_pc_measured_dose(&pc, &measured));
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN, measured);
    TEST_ASSERT_TRUE(irr_pc_reset(&pc, 2200000));
    TEST_ASSERT_TRUE(pc.lifetime_pulses_overflow);
    TEST_ASSERT_TRUE(irr_pc_start_op(&pc, &order, 43, 2300000));
    TEST_ASSERT_EQUAL_INT(IRR_VALIDITY_INVALID, irr_pc_measured_dose(&pc, &measured));
    out = step_pc(12, true, true, 2400000);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_FAULT, pc.state);
    TEST_ASSERT_FALSE(out.pump_on);
    TEST_ASSERT_FALSE(out.dose_complete);
}

static void test_lifetime_volume_saturation_preserves_finite_relative_dose(void)
{
    pc.lifetime_pulses = UINT64_MAX - 10;
    irr_pc_order_t order = {0, 2500, 30000000, 30000000};
    TEST_ASSERT_TRUE(irr_pc_start_op(&pc, &order, 42, 0));
    step_pc(0, true, true, 2000000);
    irr_pc_outputs_t out = step_pc(5, true, true, 2100000);
    TEST_ASSERT_EQUAL_UINT64(UINT64_MAX, out.lifetime_ul);
    TEST_ASSERT_EQUAL_UINT64(2500, out.dose_ul);
    out = step_pc(5, true, false, 4000000);
    TEST_ASSERT_TRUE(out.dose_complete);
    TEST_ASSERT_FALSE(pc.lifetime_pulses_overflow);
    /* A subsequent idle accumulator overflow cannot alter terminal evidence. */
    step_pc(11, true, false, 5000000);
    TEST_ASSERT_TRUE(pc.lifetime_pulses_overflow);
    uint64_t measured = 0;
    TEST_ASSERT_EQUAL_INT(IRR_VALIDITY_VALID, irr_pc_measured_dose(&pc, &measured));
    TEST_ASSERT_EQUAL_UINT64(2500, measured);
    TEST_ASSERT_TRUE(pc.dose_complete);
}

static irr_msg_t replay_start(uint64_t operation_id)
{
    irr_msg_t msg = {0};
    msg.type = IRR_MSG_PC_START;
    msg.u.pc_start.operation_id = operation_id;
    msg.u.pc_start.volume_ul = 5000;
    msg.u.pc_start.timeout_ms = 30000;
    msg.u.pc_start.permit_ms = 30000;
    return msg;
}

static void assert_replay_unchanged(const irr_msg_t *msg, uint8_t result,
                                   irr_time_us receipt)
{
    irr_pc_t before = pc;
    irr_msg_t out = {0};
    TEST_ASSERT_TRUE(irr_pc_node_apply(&pc_ctx, msg, &out, receipt));
    uint64_t id = msg->type == IRR_MSG_PC_START ? msg->u.pc_start.operation_id :
        msg->type == IRR_MSG_PC_STOP ? msg->u.pc_stop.operation_id :
        msg->u.pc_renew.operation_id;
    assert_command_result(&out, msg->type, id, result);
    TEST_ASSERT_EQUAL_MEMORY(&before, &pc, sizeof(pc));
}

static void test_lost_start_ack_after_completion_and_newer_operation(void)
{
    irr_msg_t start = replay_start(42), out = {0};
    TEST_ASSERT_TRUE(irr_pc_node_apply(&pc_ctx, &start, &out, 0));
    assert_command_result(&out, start.type, 42, IRR_COMMAND_RESULT_APPLIED);
    step_pc(0, true, true, 2000000);
    step_pc(10, true, true, 2100000);
    step_pc(10, true, false, 4000000);
    TEST_ASSERT_TRUE(pc.dose_complete);
    TEST_ASSERT_TRUE(pc.stop_verified);
    assert_replay_unchanged(&start, IRR_COMMAND_RESULT_DUPLICATE, 4100000);
    TEST_ASSERT_TRUE(irr_pc_reset(&pc, 4200000));
    assert_replay_unchanged(&start, IRR_COMMAND_RESULT_DUPLICATE, 4300000);
    TEST_ASSERT_FALSE(pc.dose_complete); /* Historical ACK is not live status. */
    irr_msg_t newer = replay_start(43);
    TEST_ASSERT_TRUE(irr_pc_node_apply(&pc_ctx, &newer, &out, 4400000));
    assert_command_result(&out, newer.type, 43, IRR_COMMAND_RESULT_APPLIED);
    assert_replay_unchanged(&start, IRR_COMMAND_RESULT_DUPLICATE, 90000000);
    for (unsigned field = 0; field < 4; ++field) {
        irr_msg_t changed = start;
        if (field == 0) changed.u.pc_start.valve_index++;
        if (field == 1) changed.u.pc_start.volume_ul = 0;
        if (field == 2) changed.u.pc_start.timeout_ms = 0;
        if (field == 3) changed.u.pc_start.permit_ms = 0;
        assert_replay_unchanged(&changed, IRR_COMMAND_RESULT_CONFLICT, 90000000);
    }
    TEST_ASSERT_EQUAL_UINT64(43, pc.active_operation_id);
}

static void test_old_renew_and_stop_replay_preserve_newer_work(void)
{
    irr_msg_t start = replay_start(42), out = {0};
    start.u.pc_start.permit_ms = 5000;
    TEST_ASSERT_TRUE(irr_pc_node_apply(&pc_ctx, &start, &out, 0));
    irr_msg_t renew = {0};
    renew.type = IRR_MSG_PC_RENEW;
    renew.u.pc_renew.operation_id = 42;
    renew.u.pc_renew.renewal_seq = 1;
    renew.u.pc_renew.permit_ms = 10000;
    TEST_ASSERT_TRUE(irr_pc_node_apply(&pc_ctx, &renew, &out, 1000));
    assert_command_result(&out, renew.type, 42, IRR_COMMAND_RESULT_APPLIED);
    irr_msg_t newer_renew = renew;
    newer_renew.u.pc_renew.renewal_seq = 2;
    newer_renew.u.pc_renew.permit_ms = 20000;
    TEST_ASSERT_TRUE(irr_pc_node_apply(&pc_ctx, &newer_renew, &out, 2000));
    assert_command_result(&out, renew.type, 42, IRR_COMMAND_RESULT_APPLIED);
    assert_replay_unchanged(&renew, IRR_COMMAND_RESULT_DUPLICATE, 3000);
    renew.u.pc_renew.permit_ms++;
    assert_replay_unchanged(&renew, IRR_COMMAND_RESULT_CONFLICT, 4000);
    renew.u.pc_renew.permit_ms--;
    irr_msg_t stop = {0};
    stop.type = IRR_MSG_PC_STOP;
    stop.u.pc_stop.operation_id = 42;
    TEST_ASSERT_TRUE(irr_pc_node_apply(&pc_ctx, &stop, &out, 5000));
    assert_command_result(&out, stop.type, 42, IRR_COMMAND_RESULT_APPLIED);
    step_pc(0, true, false, 2000000);
    TEST_ASSERT_TRUE(irr_pc_reset(&pc, 2100000));
    start.u.pc_start.operation_id = 43;
    TEST_ASSERT_TRUE(irr_pc_node_apply(&pc_ctx, &start, &out, 2200000));
    assert_command_result(&out, start.type, 43, IRR_COMMAND_RESULT_APPLIED);
    assert_replay_unchanged(&stop, IRR_COMMAND_RESULT_DUPLICATE, 2300000);
    assert_replay_unchanged(&renew, IRR_COMMAND_RESULT_DUPLICATE, 90000000);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_PRIMING, pc.state);
    TEST_ASSERT_EQUAL_UINT64(43, pc.active_operation_id);
    stop.type = IRR_MSG_STOP_ALL;
    TEST_ASSERT_TRUE(irr_pc_node_apply(&pc_ctx, &stop, &out, 2400000));
    assert_command_result(&out, stop.type, 43, IRR_COMMAND_RESULT_APPLIED);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_COASTING, pc.state);
    step_pc(0, true, false, 4000000);
    TEST_ASSERT_TRUE(irr_pc_reset(&pc, 4100000));
    start.u.pc_start.operation_id = 44;
    TEST_ASSERT_TRUE(irr_pc_node_apply(&pc_ctx, &start, &out, 4200000));
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_PRIMING, pc.state);
    TEST_ASSERT_TRUE(irr_pc_node_apply(&pc_ctx, &stop, &out, 4300000));
    assert_command_result(&out, stop.type, 44, IRR_COMMAND_RESULT_APPLIED);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_COASTING, pc.state);
}

static void test_replay_eviction_keeps_core_start_and_renewal_fences(void)
{
    irr_msg_t start = replay_start(42), out = {0};
    TEST_ASSERT_TRUE(irr_pc_node_apply(&pc_ctx, &start, &out, 0));
    irr_msg_t renew = {0};
    renew.type = IRR_MSG_PC_RENEW;
    renew.u.pc_renew.operation_id = 42;
    renew.u.pc_renew.permit_ms = 30000;
    for (uint32_t seq = 1; seq <= IRR_PC_NODE_REPLAY_CAPACITY + 1; ++seq) {
        renew.u.pc_renew.renewal_seq = seq;
        TEST_ASSERT_TRUE(irr_pc_node_apply(&pc_ctx, &renew, &out, seq * 1000));
        assert_command_result(&out, renew.type, 42, IRR_COMMAND_RESULT_APPLIED);
    }
    TEST_ASSERT_EQUAL_UINT8(IRR_PC_NODE_REPLAY_CAPACITY, pc_ctx.replay_count);
    renew.u.pc_renew.renewal_seq = 1;
    assert_replay_unchanged(&renew, IRR_COMMAND_RESULT_CONFLICT, 10000);
    step_pc(0, true, true, 2000000);
    step_pc(10, true, true, 2100000);
    step_pc(10, true, false, 4000000);
    TEST_ASSERT_TRUE(pc.dose_complete);
    assert_replay_unchanged(&start, IRR_COMMAND_RESULT_CONFLICT, 4100000);
    TEST_ASSERT_TRUE(irr_pc_reset(&pc, 4200000));
    assert_replay_unchanged(&start, IRR_COMMAND_RESULT_CONFLICT, 4300000);
    TEST_ASSERT_EQUAL_UINT8(IRR_PC_NODE_REPLAY_CAPACITY, pc_ctx.replay_count);
}

static void test_replay_fault_rearm_and_new_boot_initialization(void)
{
    irr_msg_t start = replay_start(42), out = {0};
    TEST_ASSERT_TRUE(irr_pc_node_apply(&pc_ctx, &start, &out, 0));
    step_pc(0, false, false, 1000);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_FAULT, pc.state);
    assert_replay_unchanged(&start, IRR_COMMAND_RESULT_DUPLICATE, 2000);
    TEST_ASSERT_TRUE(irr_pc_reset(&pc, 3000));
    assert_replay_unchanged(&start, IRR_COMMAND_RESULT_DUPLICATE, 4000);
    step_pc_wet(5000);
    TEST_ASSERT_FALSE(irr_pc_reset(&pc, 6000));
    assert_replay_unchanged(&start, IRR_COMMAND_RESULT_DUPLICATE, 7000);
    /* Boot initializes both lifetimes; ordinary re-arm initializes neither. */
    irr_pc_init(&pc, NULL);
    irr_pc_node_init(&pc_ctx, &pc, 1234);
    TEST_ASSERT_EQUAL_UINT8(0, pc_ctx.replay_count);
    TEST_ASSERT_EQUAL_UINT8(0, pc_ctx.replay_next);
    TEST_ASSERT_EQUAL_UINT32(1234, pc_ctx.serial);
    TEST_ASSERT_FALSE(pc_ctx.level_valid);
    TEST_ASSERT_TRUE(irr_pc_node_apply(&pc_ctx, &start, &out, 0));
    assert_command_result(&out, start.type, 42, IRR_COMMAND_RESULT_APPLIED);
}

static void test_replay_identity_separates_source_session_and_command(void)
{
    irr_msg_t start = replay_start(42), out = {0};
    TEST_ASSERT_TRUE(irr_pc_node_apply_from(&pc_ctx, &start, &out, 0, 7, 11));
    assert_command_result(&out, start.type, 42, IRR_COMMAND_RESULT_APPLIED);
    step_pc(0, true, true, 2000000);
    step_pc(10, true, true, 2100000);
    step_pc(10, true, false, 4000000);
    irr_pc_t before = pc;
    TEST_ASSERT_TRUE(irr_pc_node_apply_from(&pc_ctx, &start, &out, 4100000, 7, 11));
    assert_command_result(&out, start.type, 42, IRR_COMMAND_RESULT_DUPLICATE);
    TEST_ASSERT_TRUE(irr_pc_node_apply_from(&pc_ctx, &start, &out, 4100000, 8, 11));
    assert_command_result(&out, start.type, 42, IRR_COMMAND_RESULT_CONFLICT);
    TEST_ASSERT_TRUE(irr_pc_node_apply_from(&pc_ctx, &start, &out, 4100000, 7, 12));
    assert_command_result(&out, start.type, 42, IRR_COMMAND_RESULT_CONFLICT);
    TEST_ASSERT_TRUE(irr_pc_node_apply_from(&pc_ctx, &start, &out, 4100000, 0, 0));
    assert_command_result(&out, start.type, 42, IRR_COMMAND_RESULT_CONFLICT);
    irr_msg_t renew = {0};
    renew.type = IRR_MSG_PC_RENEW;
    renew.u.pc_renew.operation_id = 42;
    renew.u.pc_renew.renewal_seq = 1;
    renew.u.pc_renew.permit_ms = 1000;
    TEST_ASSERT_TRUE(irr_pc_node_apply_from(&pc_ctx, &renew, &out, 4100000, 7, 11));
    assert_command_result(&out, renew.type, 42, IRR_COMMAND_RESULT_CONFLICT);
    TEST_ASSERT_EQUAL_MEMORY(&before, &pc, sizeof(pc));
    TEST_ASSERT_EQUAL_UINT8(1, pc_ctx.replay_count);
}

static void test_command_result_replay_echoes_current_request_token(void)
{
    irr_msg_t start = replay_start(42);
    uint16_t session, seq;
    TEST_ASSERT_TRUE(irr_master_send_msg_token(&master, PC_ADDR, &start, &session, &seq));
    expected_type = IRR_MSG_COMMAND_RESULT;
    drive_until(got_expected, 500);
    assert_command_result(&got, start.type, 42, IRR_COMMAND_RESULT_APPLIED);
    TEST_ASSERT_EQUAL_UINT16(session, got_meta.session);
    TEST_ASSERT_EQUAL_UINT16(seq, got_meta.seq);
    TEST_ASSERT_EQUAL_UINT8(PC_ADDR, got_meta.src);
    const uint16_t first_seq = seq;
    TEST_ASSERT_TRUE(irr_master_send_msg_token(&master, PC_ADDR, &start, &session, &seq));
    drive_until(got_expected, 500);
    assert_command_result(&got, start.type, 42, IRR_COMMAND_RESULT_DUPLICATE);
    TEST_ASSERT_NOT_EQUAL(first_seq, seq);
    TEST_ASSERT_EQUAL_UINT16(session, got_meta.session);
    TEST_ASSERT_EQUAL_UINT16(seq, got_meta.seq);
    TEST_ASSERT_TRUE(irr_master_send_msg_token_exact(&master, PC_ADDR, &start, session, first_seq));
    drive_until(got_expected, 500);
    assert_command_result(&got, start.type, 42, IRR_COMMAND_RESULT_DUPLICATE);
    TEST_ASSERT_EQUAL_UINT16(first_seq, got_meta.seq);
}

static void test_wire_lost_ack_replay_after_completion_separates_sessions(void)
{
    irr_msg_t start = replay_start(42);
    uint16_t session, seq;
    TEST_ASSERT_TRUE(irr_master_send_msg_token(&master, PC_ADDR, &start, &session, &seq));
    expected_type = IRR_MSG_COMMAND_RESULT;
    drive_until(got_expected, 500);
    /* Discard the first ACK, as if lost between the PC and the requester. */
    memset(&got, 0, sizeof(got));
    const irr_time_us t0 = pc.start_received_us;
    step_pc(0, true, true, t0 + 2000000);
    step_pc(10, true, true, t0 + 2100000);
    step_pc(10, true, false, t0 + 4000000);
    TEST_ASSERT_TRUE(pc.dose_complete);
    irr_pc_t before = pc;
    irr_pc_node_ctx_t history = pc_ctx;
    now_us = t0 + 4100000;
    uint16_t retry_session, retry_seq;
    TEST_ASSERT_TRUE(irr_master_send_msg_token(&master, PC_ADDR, &start,
                                              &retry_session, &retry_seq));
    drive_until(got_expected, 500);
    assert_command_result(&got, start.type, 42, IRR_COMMAND_RESULT_DUPLICATE);
    TEST_ASSERT_EQUAL_UINT16(session, got_meta.session);
    TEST_ASSERT_EQUAL_UINT16(retry_seq, got_meta.seq);
    TEST_ASSERT_NOT_EQUAL(seq, retry_seq);
    TEST_ASSERT_EQUAL_MEMORY(&before, &pc, sizeof(pc));
    TEST_ASSERT_EQUAL_MEMORY(&history, &pc_ctx, sizeof(pc_ctx));
    irr_master_t other;
    irr_master_init(&other, &master_link, IRR_LINK_ADDR_MASTER);
    other.session = (uint16_t)(session + 1);
    TEST_ASSERT_TRUE(irr_master_send_msg(&other, PC_ADDR, &start));
    drive_until(got_expected, 500);
    assert_command_result(&got, start.type, 42, IRR_COMMAND_RESULT_CONFLICT);
    TEST_ASSERT_EQUAL_UINT16(session + 1, got_meta.session);
    TEST_ASSERT_EQUAL_UINT16(seq, got_meta.seq);
    TEST_ASSERT_EQUAL_MEMORY(&before, &pc, sizeof(pc));
    TEST_ASSERT_EQUAL_MEMORY(&history, &pc_ctx, sizeof(pc_ctx));

    /* A newer operation does not turn the old session's retained ACK into
     * permission, nor allow the other session to claim that acceptance. */
    start.u.pc_start.operation_id = 43;
    send_start_frame(&start);
    TEST_ASSERT_EQUAL_UINT8(IRR_COMMAND_RESULT_APPLIED, got.u.command_result.result);
    before = pc;
    start.u.pc_start.operation_id = 42;
    TEST_ASSERT_TRUE(irr_master_send_msg(&master, PC_ADDR, &start));
    drive_until(got_expected, 500);
    assert_command_result(&got, start.type, 42, IRR_COMMAND_RESULT_DUPLICATE);
    TEST_ASSERT_EQUAL_MEMORY(&before, &pc, sizeof(pc));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_lost_start_ack_after_completion_and_newer_operation);
    RUN_TEST(test_old_renew_and_stop_replay_preserve_newer_work);
    RUN_TEST(test_replay_eviction_keeps_core_start_and_renewal_fences);
    RUN_TEST(test_replay_fault_rearm_and_new_boot_initialization);
    RUN_TEST(test_replay_identity_separates_source_session_and_command);
    RUN_TEST(test_command_result_replay_echoes_current_request_token);
    RUN_TEST(test_wire_lost_ack_replay_after_completion_separates_sessions);
    RUN_TEST(test_invalid_volume_core_and_wire_never_mutate);
    RUN_TEST(test_largest_known_finite_doses_complete_and_replay);
    RUN_TEST(test_volume_saturation_faults_without_fake_completion);
    RUN_TEST(test_getter_rejects_active_and_latched_sentinel_products);
    RUN_TEST(test_pulse_accumulator_overflow_is_sticky_not_finite_completion);
    RUN_TEST(test_lifetime_volume_saturation_preserves_finite_relative_dose);
    RUN_TEST(test_hello_ack_role_pc);
    RUN_TEST(test_reordered_stop_fences_start_without_fabricating_completion);
    RUN_TEST(test_idle_stop_fence_preserves_fault_and_uncertain_terminal);
    RUN_TEST(test_wire_start_retry_requires_original_intent_even_after_renewal);
    RUN_TEST(test_core_start_retry_cannot_change_absolute_order);
    RUN_TEST(test_wire_renewal_retry_requires_same_duration);
    RUN_TEST(test_renewal_sequences_are_nonzero_and_never_wrap);
    RUN_TEST(test_duplicate_renewal_does_not_bypass_expiry_or_real_fault);
    RUN_TEST(test_idle_cancellation_preserves_completed_meter_evidence);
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
