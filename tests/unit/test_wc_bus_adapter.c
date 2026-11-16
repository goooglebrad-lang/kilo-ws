// Requirements: COM-T-009, WC-T-010
#include "unity.h"
#include "controllers/wc/ccu/bus_adapter.h"
#include "shared/comm/link.h"
#include <string.h>

static irr_wc_bus_adapter_t adapter;
static irr_master_t master;
static irr_byte_link_t link;
static uint8_t rx[IRR_LINK_FRAME_MAX];
static size_t rx_len, rx_pos;
static bool busy;
static irr_bus_completion_t results[20];
static unsigned result_count, sends;

static size_t tx(void *ctx, const uint8_t *bytes, size_t len)
{
    (void)ctx; (void)bytes;
    ++sends;
    busy = true;
    return len;
}
static size_t available(void *ctx) { (void)ctx; return rx_len - rx_pos; }
static size_t read_bytes(void *ctx, uint8_t *out, size_t cap)
{
    (void)ctx;
    size_t count = rx_len - rx_pos;
    if (count > cap) count = cap;
    memcpy(out, rx + rx_pos, count);
    rx_pos += count;
    return count;
}
static bool idle(void *ctx) { (void)ctx; return !busy; }
static void result(void *ctx, const irr_bus_completion_t *completion)
{
    (void)ctx;
    TEST_ASSERT_TRUE(result_count < 20);
    results[result_count++] = *completion;
}
void setUp(void)
{
    memset(results, 0, sizeof(results));
    result_count = sends = 0;
    rx_len = rx_pos = 0;
    busy = false;
    link = (irr_byte_link_t){ .tx = tx, .rx_available = available,
                             .rx_read = read_bytes, .idle = idle };
    irr_master_init(&master, &link, IRR_LINK_ADDR_MASTER);
    irr_bus_service_config_t config;
    irr_bus_service_config_default(&config);
    config.turnaround_us = 10;
    config.response_timeout_us = 100;
    config.send_timeout_us = 100;
    config.rx_grace_us = 10;
    irr_wc_bus_adapter_init(&adapter, &master, &config, result, NULL);
}
void tearDown(void) {}

static irr_bus_submit_result_t submit(irr_msg_type_t type, uint64_t op, uint32_t tag)
{
    irr_msg_t msg = {0};
    msg.type = type;
    /* Scoped mutation IDs share the first payload member. */
    msg.u.pc_stop.operation_id = op;
    return irr_wc_bus_adapter_submit(&adapter, 3, &msg, op, tag, 0);
}
static void start(void)
{
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE, irr_wc_bus_adapter_step(&adapter, 0));
    busy = false;
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE, irr_wc_bus_adapter_step(&adapter, 1));
}
static void inject(const irr_msg_t *msg, uint8_t src, uint16_t seq_offset)
{
    irr_link_frame_t frame = {0};
    frame.src = src;
    frame.dst = IRR_LINK_ADDR_MASTER;
    frame.session = adapter.service.active.token_session;
    frame.seq = adapter.service.active.token_seq + seq_offset;
    size_t len = 0;
    TEST_ASSERT_EQUAL(IRR_CODEC_OK,
        irr_msg_pack(msg, frame.payload, sizeof(frame.payload), &len));
    frame.payload_len = (uint8_t)len;
    rx_pos = 0;
    TEST_ASSERT_EQUAL(IRR_LINK_OK,
        irr_link_frame_pack(&frame, rx, sizeof(rx), &rx_len));
}
static void deliver(irr_time_us now)
{
    (void)irr_wc_bus_adapter_step(&adapter, now);
    (void)irr_wc_bus_adapter_step(&adapter, now);
}

static void test_queue_full_and_protective_priority(void)
{
    for (unsigned i = 0; i < IRR_BUS_SERVICE_QUEUE_DEPTH; ++i)
        TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK, submit(IRR_MSG_PC_STATUS, 42, i));
    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_FULL, submit(IRR_MSG_PC_START, 42, 9));
    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK, submit(IRR_MSG_PC_STOP, 42, 10));
    TEST_ASSERT_EQUAL_UINT(IRR_BUS_SERVICE_QUEUE_DEPTH, result_count);
    for (unsigned i = 0; i < result_count; ++i) {
        TEST_ASSERT_EQUAL(IRR_BUS_EVENT_CANCELLED, results[i].event);
        TEST_ASSERT_EQUAL(IRR_BUS_CANCEL_SAFETY_PURGE, results[i].cancel_reason);
    }
    start();
    TEST_ASSERT_EQUAL(IRR_MSG_PC_STOP, adapter.service.active.request.msg.type);
    TEST_ASSERT_EQUAL_UINT(1, sends);
}

static void test_lost_ack_is_timeout_not_acceptance(void)
{
    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK, submit(IRR_MSG_PC_START, 42, 1));
    start();
    deliver(101);
    TEST_ASSERT_EQUAL_UINT(1, result_count);
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_TIMEOUT, results[0].event);
    TEST_ASSERT_FALSE(results[0].has_response);
    TEST_ASSERT_EQUAL_UINT(1, sends); /* no unsafe protocol replay */
}

static void test_command_tuple_mismatch_duplicate_and_nonterminal_acceptance(void)
{
    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK, submit(IRR_MSG_PC_START, 42, 1));
    start();
    irr_msg_t reply = { .type = IRR_MSG_COMMAND_RESULT };
    reply.u.command_result.command = IRR_MSG_PC_START;
    reply.u.command_result.operation_id = 42;
    reply.u.command_result.result = IRR_COMMAND_RESULT_APPLIED;
    inject(&reply, 4, 0); deliver(20);
    inject(&reply, 3, 1); deliver(21);
    reply.u.command_result.command = IRR_MSG_PC_STOP;
    inject(&reply, 3, 0); deliver(22);
    reply.u.command_result.command = IRR_MSG_PC_START;
    reply.u.command_result.operation_id = 41;
    inject(&reply, 3, 0); deliver(23);
    TEST_ASSERT_EQUAL_UINT(0, result_count);
    reply.u.command_result.operation_id = 42;
    inject(&reply, 3, 0);
    /* Retain duplicate bytes before active completion clears the token. */
    uint8_t duplicate[IRR_LINK_FRAME_MAX];
    size_t len = rx_len;
    memcpy(duplicate, rx, len);
    deliver(24);
    TEST_ASSERT_EQUAL_UINT(1, result_count);
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_COMPLETE, results[0].event);
    TEST_ASSERT_EQUAL(IRR_MSG_COMMAND_RESULT, results[0].response.type);
    TEST_ASSERT_NOT_EQUAL(IRR_MSG_PC_STATUS_ACK, results[0].response.type);
    memcpy(rx, duplicate, len); rx_len = len; rx_pos = 0;
    deliver(25);
    TEST_ASSERT_EQUAL_UINT(1, result_count);
    TEST_ASSERT_EQUAL_UINT(2, adapter.service.responses_wrong_operation);
}

static void test_status_operation_and_duplicate_are_not_new_facts(void)
{
    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_INVALID, submit(IRR_MSG_PC_STATUS, 0, 1));
    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK, submit(IRR_MSG_PC_STATUS, 42, 1));
    start();
    irr_msg_t reply = { .type = IRR_MSG_PC_STATUS_ACK };
    reply.u.pc_status_ack.operation_id = 41;
    inject(&reply, 3, 0); deliver(20);
    TEST_ASSERT_EQUAL_UINT(0, result_count);
    reply.u.pc_status_ack.operation_id = 42;
    inject(&reply, 3, 0);
    uint8_t duplicate[IRR_LINK_FRAME_MAX];
    size_t len = rx_len;
    memcpy(duplicate, rx, len);
    deliver(21);
    memcpy(rx, duplicate, len); rx_len = len; rx_pos = 0;
    deliver(22);
    TEST_ASSERT_EQUAL_UINT(1, result_count);
    TEST_ASSERT_EQUAL_UINT64(42, results[0].response.u.pc_status_ack.operation_id);
}

static void test_active_poll_preemption_preserves_response_window(void)
{
    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK, submit(IRR_MSG_STATUS, 42, 1));
    start();
    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK, submit(IRR_MSG_CLOSE, 42, 2));
    TEST_ASSERT_EQUAL_UINT(1, result_count);
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_CANCELLED, results[0].event);
    deliver(20);
    TEST_ASSERT_EQUAL_UINT(1, sends);
    deliver(111);
    TEST_ASSERT_EQUAL_UINT(2, sends);
    TEST_ASSERT_EQUAL(IRR_MSG_CLOSE, adapter.service.active.request.msg.type);
}

static void test_queued_requests_have_finite_send_deadline(void)
{
    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK, submit(IRR_MSG_PC_START, 42, 1));
    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK, submit(IRR_MSG_PC_STATUS, 42, 2));
    /* Neither request may be sent after its queue/send-by deadline. */
    deliver(IRR_WC_BUS_QUEUE_TIMEOUT_US);
    TEST_ASSERT_EQUAL_UINT(2, result_count);
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_SEND_FAILED, results[0].event);
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_SEND_FAILED, results[1].event);
    TEST_ASSERT_EQUAL_UINT(0, sends);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_queue_full_and_protective_priority);
    RUN_TEST(test_lost_ack_is_timeout_not_acceptance);
    RUN_TEST(test_command_tuple_mismatch_duplicate_and_nonterminal_acceptance);
    RUN_TEST(test_status_operation_and_duplicate_are_not_new_facts);
    RUN_TEST(test_active_poll_preemption_preserves_response_window);
    RUN_TEST(test_queued_requests_have_finite_send_deadline);
    return UNITY_END();
}
