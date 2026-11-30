#include "unity.h"
#include "shared/comm/master_runtime.h"
#include "shared/comm/bus_service.h"
#include "controllers/wc/ccu/bus_adapter.h"
#include <string.h>

typedef struct {
    uint8_t bytes[IRR_LINK_FRAME_MAX], transmitted[IRR_LINK_FRAME_MAX];
    size_t length, position, visible, tx_length;
    unsigned reads, writes;
    bool flood, zero_read, bad_count, busy;
    unsigned tx_mode; /* 0: complete, 1: rejected, 2: partial */
} fake_t;
static fake_t fake;
static irr_byte_link_t link;
static irr_master_t master;
static irr_bus_completion_t notifications[IRR_BUS_SERVICE_QUEUE_DEPTH + 2u];
static unsigned reported;
static bool idle(void *ctx) { fake_t *f = ctx; return !f->busy && !f->flood; }
static size_t available(void *ctx) {
    fake_t *f = ctx;
    return f->flood || f->zero_read || f->bad_count ? 1u : f->visible - f->position;
}
static size_t read_byte(void *ctx, uint8_t *out, size_t capacity) {
    fake_t *f = ctx; ++f->reads;
    if (f->flood && f->reads > IRR_MASTER_RX_BUDGET) TEST_FAIL_MESSAGE("unbounded receive service");
    if (f->zero_read || !capacity) return 0;
    if (f->bad_count) { *out = 0; return capacity + 1u; }
    if (f->flood) { *out = 0; return 1; }
    if (f->position == f->visible) return 0;
    *out = f->bytes[f->position++]; return 1;
}
static size_t transmit(void *ctx, const uint8_t *bytes, size_t length) {
    fake_t *f = ctx; ++f->writes; f->tx_length = length;
    if (length <= sizeof(f->transmitted)) memcpy(f->transmitted, bytes, length);
    return f->tx_mode == 1 ? 0 : f->tx_mode == 2 ? length / 2u : length;
}
static void notification(void *ctx, const irr_bus_completion_t *completion) {
    (void)ctx;
    TEST_ASSERT_LESS_THAN_UINT(sizeof(notifications) / sizeof(notifications[0]), reported);
    notifications[reported++] = *completion;
}
void setUp(void) {
    memset(&fake, 0, sizeof(fake)); memset(&link, 0, sizeof(link));
    link.ctx = &fake; link.tx = transmit; link.rx_available = available;
    link.rx_read = read_byte; link.idle = idle;
    irr_master_init(&master, &link, 0);
    reported = 0; memset(notifications, 0, sizeof(notifications));
}
void tearDown(void) {}
static irr_msg_t hello(void) { irr_msg_t msg = {0}; msg.type = IRR_MSG_HELLO; return msg; }
static void reply_token(uint16_t seq) {
    irr_msg_t msg = {0}; msg.type = IRR_MSG_HELLO;
    irr_link_frame_t frame = {0}; size_t length;
    frame.dst = 0; frame.src = 1; frame.session = 1; frame.seq = seq;
    TEST_ASSERT_EQUAL_INT(IRR_CODEC_OK, irr_msg_pack(&msg, frame.payload, sizeof(frame.payload), &length));
    frame.payload_len = (uint8_t)length;
    TEST_ASSERT_EQUAL_INT(IRR_LINK_OK, irr_link_frame_pack(&frame, fake.bytes, sizeof(fake.bytes), &fake.length));
}
static void reply(void) { reply_token(17); }
static void bounded_flood_returns_and_deadlines_still_advance(void) {
    fake.flood = true;
    irr_msg_t msg; irr_master_rx_meta_t meta;
    TEST_ASSERT_FALSE(irr_master_receive_meta(&master, &msg, &meta));
    TEST_ASSERT_EQUAL_UINT(IRR_MASTER_RX_BUDGET, fake.reads);
    TEST_ASSERT_EQUAL_UINT(0, master.rx_messages);
    irr_bus_service_t service; irr_bus_service_init(&service, &master, NULL);
    irr_bus_request_t request = {0}; request.cls = IRR_BUS_CLASS_POLL;
    request.dst = 1; request.msg = hello(); request.expected_type = IRR_MSG_COUNT;
    request.queued_deadline_us = 20;
    TEST_ASSERT_EQUAL_INT(IRR_BUS_SUBMIT_OK, irr_bus_service_submit(&service, &request));
    irr_bus_completion_t result;
    fake.reads = 0;
    TEST_ASSERT_EQUAL_INT(IRR_BUS_EVENT_NONE, irr_bus_service_step(&service, 0, &result));
    TEST_ASSERT_TRUE(fake.reads <= IRR_BUS_SERVICE_RX_BUDGET);
    fake.reads = 0;
    TEST_ASSERT_EQUAL_INT(IRR_BUS_EVENT_SEND_FAILED, irr_bus_service_step(&service, 20, &result));
    TEST_ASSERT_TRUE(fake.reads <= IRR_BUS_SERVICE_RX_BUDGET);
    TEST_ASSERT_EQUAL_UINT(0, fake.writes);
    TEST_ASSERT_FALSE(result.has_response);
}
static void budget_exhaustion_and_zero_reads_do_not_create_idle_frames(void) {
    reply(); fake.visible = fake.length;
    irr_msg_t msg; irr_master_rx_meta_t meta; size_t budget = 3;
    TEST_ASSERT_FALSE(irr_master_receive_meta_budget(&master, &msg, &meta, &budget));
    TEST_ASSERT_EQUAL_UINT(0, budget); TEST_ASSERT_EQUAL_UINT(3, master.parser.len);
    TEST_ASSERT_FALSE(irr_master_receive_meta_budget(&master, &msg, &meta, &budget));
    TEST_ASSERT_EQUAL_UINT(0, master.parser.idle);
    fake.zero_read = true;
    TEST_ASSERT_FALSE(irr_master_receive_meta(&master, &msg, &meta));
    TEST_ASSERT_EQUAL_UINT(3, master.parser.len); TEST_ASSERT_EQUAL_UINT(0, master.parser.idle);
    TEST_ASSERT_EQUAL_UINT(1, master.rx_read_stalls);
    fake.zero_read = false;
    TEST_ASSERT_FALSE(irr_master_receive_meta(&master, &msg, &meta));
    TEST_ASSERT_TRUE(irr_master_receive_meta(&master, &msg, &meta));
    TEST_ASSERT_EQUAL_UINT(17, meta.seq); TEST_ASSERT_EQUAL_UINT(1, meta.session);
    TEST_ASSERT_EQUAL_UINT(1, master.rx_messages);
}
static void receive_flood_cannot_extend_response_grace_forever(void) {
    irr_bus_service_config_t config; irr_bus_service_config_default(&config);
    config.response_timeout_us = 5; config.send_timeout_us = 20;
    config.turnaround_us = 0; config.rx_grace_us = 2;
    irr_bus_service_t service; irr_bus_service_init(&service, &master, &config);
    irr_bus_request_t request = {0}; request.cls = IRR_BUS_CLASS_POLL;
    request.dst = 1; request.msg = hello(); request.expected_type = IRR_MSG_HELLO_ACK;
    TEST_ASSERT_EQUAL_INT(IRR_BUS_SUBMIT_OK, irr_bus_service_submit(&service, &request));
    irr_bus_completion_t result;
    TEST_ASSERT_EQUAL_INT(IRR_BUS_EVENT_NONE, irr_bus_service_step(&service, 0, &result));
    TEST_ASSERT_EQUAL_INT(IRR_BUS_EVENT_NONE, irr_bus_service_step(&service, 1, &result));
    TEST_ASSERT_EQUAL_UINT(1, fake.writes);
    fake.flood = true; fake.reads = 0;
    TEST_ASSERT_EQUAL_INT(IRR_BUS_EVENT_NONE, irr_bus_service_step(&service, 6, &result));
    TEST_ASSERT_TRUE(fake.reads <= IRR_BUS_SERVICE_RX_BUDGET);
    fake.reads = 0;
    TEST_ASSERT_EQUAL_INT(IRR_BUS_EVENT_TIMEOUT, irr_bus_service_step(&service, 8, &result));
    TEST_ASSERT_TRUE(fake.reads <= IRR_BUS_SERVICE_RX_BUDGET);
    TEST_ASSERT_FALSE(result.has_response); TEST_ASSERT_EQUAL_UINT(0, service.responses_accepted);
}
static void malformed_receive_count_fences_and_clears_partial(void) {
    reply(); fake.visible = 3;
    irr_msg_t msg; irr_master_rx_meta_t meta;
    TEST_ASSERT_FALSE(irr_master_receive_meta(&master, &msg, &meta));
    fake.bad_count = true; master.rx_read_errors = UINT32_MAX;
    TEST_ASSERT_FALSE(irr_master_receive_meta(&master, &msg, &meta));
    TEST_ASSERT_TRUE(master.rx_contract_fault); TEST_ASSERT_EQUAL_UINT(0, master.parser.len);
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, master.rx_read_errors);
    unsigned reads = fake.reads;
    TEST_ASSERT_FALSE(irr_master_receive_meta(&master, &msg, &meta));
    TEST_ASSERT_EQUAL_UINT(reads, fake.reads); TEST_ASSERT_EQUAL_UINT(0, master.rx_messages);
    msg = hello();
    TEST_ASSERT_EQUAL_INT(IRR_MASTER_TX_LINK_FAULT,
        irr_master_send_msg_token_status(&master, 1, &msg, NULL, NULL));
    TEST_ASSERT_EQUAL_UINT(0, fake.writes);
}
static void last_fresh_token_is_valid_and_never_wraps(void) {
    irr_msg_t msg = hello(); uint16_t session = 7, seq = 7;
    master.tx_seq = UINT16_MAX - 1u;
    TEST_ASSERT_EQUAL_INT(IRR_MASTER_TX_OK, irr_master_send_msg_token_status(&master, 1, &msg, &session, &seq));
    TEST_ASSERT_EQUAL_UINT16(UINT16_MAX, seq); TEST_ASSERT_EQUAL_UINT16(1, session);
    irr_link_frame_t frame;
    TEST_ASSERT_EQUAL_INT(IRR_LINK_OK, irr_link_frame_unpack(fake.transmitted, fake.tx_length, &frame));
    TEST_ASSERT_EQUAL_UINT16(UINT16_MAX, frame.seq);
    TEST_ASSERT_FALSE(irr_master_tokens_available(&master));
    session = seq = 7;
    TEST_ASSERT_EQUAL_INT(IRR_MASTER_TX_EXHAUSTED, irr_master_send_msg_token_status(&master, 1, &msg, &session, &seq));
    TEST_ASSERT_EQUAL_UINT(1, fake.writes); TEST_ASSERT_EQUAL_UINT16(7, seq);
    TEST_ASSERT_EQUAL_UINT16(UINT16_MAX, master.tx_seq);
}
static void malformed_payload_never_publishes_frame_metadata(void) {
    irr_link_frame_t frame = {0};
    frame.src = 1; frame.dst = 0; frame.session = 12; frame.seq = 13;
    frame.payload[0] = 255; frame.payload_len = 1;
    TEST_ASSERT_EQUAL_INT(IRR_LINK_OK, irr_link_frame_pack(&frame, fake.bytes, sizeof(fake.bytes), &fake.length));
    fake.visible = fake.length;
    irr_msg_t msg; irr_master_rx_meta_t meta;
    memset(&msg, 0xff, sizeof(msg)); memset(&meta, 0xff, sizeof(meta));
    TEST_ASSERT_FALSE(irr_master_receive_meta(&master, &msg, &meta));
    TEST_ASSERT_FALSE(irr_master_receive_meta(&master, &msg, &meta));
    TEST_ASSERT_EQUAL_UINT(0, meta.session); TEST_ASSERT_EQUAL_UINT(0, meta.seq);
    TEST_ASSERT_EQUAL_UINT(0, master.rx_messages); TEST_ASSERT_FALSE(master.rx_contract_fault);
    fake.position = 0; reply(); fake.visible = fake.length; master.rx_messages = UINT32_MAX;
    TEST_ASSERT_FALSE(irr_master_receive_meta(&master, &msg, &meta));
    TEST_ASSERT_TRUE(irr_master_receive_meta(&master, &msg, &meta));
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, master.rx_messages);
}
static void rejected_last_token_can_retry_but_partial_consumes_it(void) {
    irr_msg_t msg = hello(); master.tx_seq = UINT16_MAX - 1u;
    fake.busy = true;
    TEST_ASSERT_EQUAL_INT(IRR_MASTER_TX_BUSY, irr_master_send_msg_token_status(&master, 1, &msg, NULL, NULL));
    TEST_ASSERT_EQUAL_UINT(0, fake.writes); TEST_ASSERT_TRUE(irr_master_tokens_available(&master));
    fake.busy = false;
    fake.tx_mode = 1;
    TEST_ASSERT_EQUAL_INT(IRR_MASTER_TX_REJECTED, irr_master_send_msg_token_status(&master, 1, &msg, NULL, NULL));
    TEST_ASSERT_TRUE(irr_master_tokens_available(&master));
    fake.tx_mode = 2;
    TEST_ASSERT_EQUAL_INT(IRR_MASTER_TX_PARTIAL, irr_master_send_msg_token_status(&master, 1, &msg, NULL, NULL));
    TEST_ASSERT_EQUAL_UINT16(UINT16_MAX, master.tx_seq);
    TEST_ASSERT_EQUAL_INT(IRR_MASTER_TX_EXHAUSTED, irr_master_send_msg_token_status(&master, 1, &msg, NULL, NULL));
    TEST_ASSERT_EQUAL_UINT(2, fake.writes);
}
static void last_outstanding_reply_completes_before_new_work_faults(void) {
    irr_bus_service_t service; irr_bus_service_init(&service, &master, NULL);
    irr_bus_request_t request = {0}; request.cls = IRR_BUS_CLASS_POLL;
    request.dst = 1; request.msg = hello(); request.expected_type = IRR_MSG_HELLO; request.tag = 1;
    master.tx_seq = UINT16_MAX - 1u;
    TEST_ASSERT_EQUAL_INT(IRR_BUS_SUBMIT_OK, irr_bus_service_submit(&service, &request));
    irr_bus_completion_t result;
    TEST_ASSERT_EQUAL_INT(IRR_BUS_EVENT_NONE, irr_bus_service_step(&service, 0, &result));
    request.tag = 2;
    TEST_ASSERT_EQUAL_INT(IRR_BUS_SUBMIT_OK, irr_bus_service_submit(&service, &request));
    TEST_ASSERT_EQUAL_INT(IRR_BUS_EVENT_NONE, irr_bus_service_step(&service, 1, &result));
    reply_token(UINT16_MAX); fake.visible = fake.length;
    TEST_ASSERT_EQUAL_INT(IRR_BUS_EVENT_NONE, irr_bus_service_step(&service, 2000, &result));
    TEST_ASSERT_EQUAL_INT(IRR_BUS_EVENT_COMPLETE, irr_bus_service_step(&service, 2001, &result));
    TEST_ASSERT_EQUAL_UINT(1, result.tag); TEST_ASSERT_EQUAL_UINT16(UINT16_MAX, result.seq);
    TEST_ASSERT_TRUE(result.has_response); TEST_ASSERT_FALSE(service.fault_latched);
    TEST_ASSERT_EQUAL_INT(IRR_BUS_EVENT_BUS_FAULT, irr_bus_service_step(&service, 4000, &result));
    TEST_ASSERT_EQUAL_INT(IRR_BUS_FAULT_TOKEN_UNAVAILABLE, result.fault_reason);
    TEST_ASSERT_EQUAL_UINT(1, fake.writes);
}
static void zero_session_and_unissued_exact_tokens_cannot_send(void) {
    irr_msg_t msg = hello(); master.session = 0;
    TEST_ASSERT_EQUAL_INT(IRR_MASTER_TX_INVALID_SESSION, irr_master_send_msg_token_status(&master, 1, &msg, NULL, NULL));
    master.session = 1;
    TEST_ASSERT_EQUAL_INT(IRR_MASTER_TX_INVALID_TOKEN, irr_master_send_msg_token_exact_status(&master, 1, &msg, 1, 1));
    TEST_ASSERT_EQUAL_UINT(0, fake.writes);
    TEST_ASSERT_TRUE(irr_master_send_msg(&master, 1, &msg));
    TEST_ASSERT_EQUAL_INT(IRR_MASTER_TX_INVALID_SESSION, irr_master_send_msg_token_exact_status(&master, 1, &msg, 2, 1));
    TEST_ASSERT_EQUAL_INT(IRR_MASTER_TX_INVALID_TOKEN, irr_master_send_msg_token_exact_status(&master, 1, &msg, 1, 0));
    TEST_ASSERT_EQUAL_INT(IRR_MASTER_TX_OK, irr_master_send_msg_token_exact_status(&master, 1, &msg, 1, 1));
    TEST_ASSERT_EQUAL_UINT(2, fake.writes); TEST_ASSERT_EQUAL_UINT16(1, master.tx_seq);
}
static void adapter_fault_reports_every_request_and_never_restarts_session(void) {
    irr_wc_bus_adapter_t adapter;
    irr_wc_bus_adapter_init(&adapter, &master, NULL, notification, NULL);
    irr_msg_t msg = hello(); msg.type = IRR_MSG_PC_STATUS;
    for (uint32_t tag = 1; tag <= 3; ++tag)
        TEST_ASSERT_EQUAL_INT(IRR_BUS_SUBMIT_OK, irr_wc_bus_adapter_submit(&adapter, 1, &msg, 42, tag, 0));
    master.tx_seq = UINT16_MAX;
    TEST_ASSERT_EQUAL_INT(IRR_BUS_EVENT_BUS_FAULT, irr_wc_bus_adapter_step(&adapter, 0));
    TEST_ASSERT_EQUAL_UINT(4, reported);
    for (unsigned i = 0; i < 3; ++i) {
        TEST_ASSERT_EQUAL_UINT(i + 1, notifications[i].tag);
        TEST_ASSERT_EQUAL_INT(IRR_BUS_EVENT_CANCELLED, notifications[i].event);
        TEST_ASSERT_EQUAL_INT(IRR_BUS_FAULT_TOKEN_UNAVAILABLE, notifications[i].fault_reason);
        TEST_ASSERT_FALSE(notifications[i].has_response);
    }
    TEST_ASSERT_EQUAL_INT(IRR_BUS_EVENT_BUS_FAULT, notifications[3].event);
    TEST_ASSERT_EQUAL_UINT(0, fake.writes);
    TEST_ASSERT_EQUAL_INT(IRR_BUS_SUBMIT_FAULT, irr_wc_bus_adapter_submit(&adapter, 1, &msg, 42, 4, 1));
    reply(); fake.visible = fake.length;
    unsigned reads = fake.reads;
    TEST_ASSERT_EQUAL_INT(IRR_BUS_EVENT_NONE, irr_wc_bus_adapter_step(&adapter, 1));
    TEST_ASSERT_EQUAL_UINT(reads, fake.reads);
    TEST_ASSERT_EQUAL_UINT(0, adapter.service.responses_accepted);
    TEST_ASSERT_EQUAL_UINT(4, reported);
    irr_wc_bus_adapter_init(&adapter, &master, NULL, notification, NULL);
    TEST_ASSERT_EQUAL_INT(IRR_BUS_SUBMIT_OK, irr_wc_bus_adapter_submit(&adapter, 1, &msg, 42, 5, 2));
    TEST_ASSERT_EQUAL_INT(IRR_BUS_EVENT_BUS_FAULT, irr_wc_bus_adapter_step(&adapter, 2));
    TEST_ASSERT_EQUAL_UINT16(UINT16_MAX, master.tx_seq); TEST_ASSERT_EQUAL_UINT16(1, master.session);
    TEST_ASSERT_EQUAL_UINT(0, fake.writes);
}
static void receive_contract_fault_reaches_adapter_before_dispatch(void) {
    irr_wc_bus_adapter_t adapter;
    irr_wc_bus_adapter_init(&adapter, &master, NULL, notification, NULL);
    irr_msg_t msg = hello(); msg.type = IRR_MSG_PC_STATUS;
    TEST_ASSERT_EQUAL_INT(IRR_BUS_SUBMIT_OK, irr_wc_bus_adapter_submit(&adapter, 1, &msg, 42, 9, 0));
    fake.bad_count = true;
    TEST_ASSERT_EQUAL_INT(IRR_BUS_EVENT_BUS_FAULT, irr_wc_bus_adapter_step(&adapter, 0));
    TEST_ASSERT_EQUAL_UINT(2, reported);
    TEST_ASSERT_EQUAL_INT(IRR_BUS_FAULT_RX_CONTRACT, notifications[0].fault_reason);
    TEST_ASSERT_EQUAL_UINT(9, notifications[0].tag);
    TEST_ASSERT_EQUAL_UINT(0, fake.writes);
}
static void invalid_session_fault_is_not_silently_replaced(void) {
    irr_wc_bus_adapter_t adapter; master.session = 0;
    irr_wc_bus_adapter_init(&adapter, &master, NULL, notification, NULL);
    irr_msg_t msg = hello(); msg.type = IRR_MSG_PC_STATUS;
    TEST_ASSERT_EQUAL_INT(IRR_BUS_SUBMIT_OK, irr_wc_bus_adapter_submit(&adapter, 1, &msg, 42, 10, 0));
    TEST_ASSERT_EQUAL_INT(IRR_BUS_EVENT_BUS_FAULT, irr_wc_bus_adapter_step(&adapter, 0));
    TEST_ASSERT_EQUAL_INT(IRR_BUS_FAULT_TOKEN_UNAVAILABLE, notifications[0].fault_reason);
    TEST_ASSERT_EQUAL_UINT(0, master.session); TEST_ASSERT_EQUAL_UINT(0, fake.writes);
}
int main(void) {
    UNITY_BEGIN();
    RUN_TEST(bounded_flood_returns_and_deadlines_still_advance);
    RUN_TEST(budget_exhaustion_and_zero_reads_do_not_create_idle_frames);
    RUN_TEST(receive_flood_cannot_extend_response_grace_forever);
    RUN_TEST(malformed_receive_count_fences_and_clears_partial);
    RUN_TEST(last_fresh_token_is_valid_and_never_wraps);
    RUN_TEST(malformed_payload_never_publishes_frame_metadata);
    RUN_TEST(rejected_last_token_can_retry_but_partial_consumes_it);
    RUN_TEST(last_outstanding_reply_completes_before_new_work_faults);
    RUN_TEST(zero_session_and_unissued_exact_tokens_cannot_send);
    RUN_TEST(adapter_fault_reports_every_request_and_never_restarts_session);
    RUN_TEST(receive_contract_fault_reaches_adapter_before_dispatch);
    RUN_TEST(invalid_session_fault_is_not_silently_replaced);
    return UNITY_END();
}
