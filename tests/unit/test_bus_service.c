// Requirements: COM-T-003, COM-T-009
#include "unity.h"

#include <string.h>

#include "shared/comm/bus_service.h"
#include "shared/comm/link.h"
#include "shared/comm/master_runtime.h"
#include "shared/comm/message.h"

#define DEV_ADDR ((irr_link_addr_t)3u)
#define OTHER_ADDR ((irr_link_addr_t)4u)
#define TURNAROUND_US 100
#define RESPONSE_TIMEOUT_US 1000
#define SEND_TIMEOUT_US 5000
#define SEND_BACKOFF_US 50
#define RX_GRACE_US 200
#define SEND_RETRY_LIMIT 1u
#define TX_CAPTURE_DEPTH 16u
#define CANCEL_CAPTURE_DEPTH 16u

typedef enum {
    TX_ACCEPT = 0,
    TX_REJECT = 1,
    TX_PARTIAL = 2
} fake_tx_mode_t;

typedef struct {
    uint8_t rx[IRR_LINK_FRAME_MAX];
    size_t rx_len;
    size_t rx_pos;

    uint8_t tx[TX_CAPTURE_DEPTH][IRR_LINK_FRAME_MAX];
    size_t tx_len[TX_CAPTURE_DEPTH];
    uint32_t tx_count;
    uint32_t tx_calls;
    fake_tx_mode_t tx_mode;

    bool wire_busy;
} fake_link_t;

static fake_link_t fake;
static irr_byte_link_t link;
static irr_master_t master;
static irr_bus_service_t service;
static irr_bus_completion_t cancelled[CANCEL_CAPTURE_DEPTH];
static uint32_t cancelled_count;

static size_t fake_tx(void *ctx, const uint8_t *data, size_t len)
{
    fake_link_t *f = (fake_link_t *)ctx;

    f->tx_calls++;
    if (f->wire_busy || len > IRR_LINK_FRAME_MAX) {
        return 0u;
    }
    if (f->tx_mode == TX_REJECT) {
        return 0u;
    }
    if (f->tx_mode == TX_PARTIAL) {
        f->wire_busy = true;
        return len - 1u;
    }
    if (f->tx_count >= TX_CAPTURE_DEPTH) {
        return 0u;
    }
    memcpy(f->tx[f->tx_count], data, len);
    f->tx_len[f->tx_count] = len;
    f->tx_count++;
    f->wire_busy = true;
    return len;
}

static size_t fake_rx_available(void *ctx)
{
    fake_link_t *f = (fake_link_t *)ctx;
    return f->rx_len - f->rx_pos;
}

static size_t fake_rx_read(void *ctx, uint8_t *buf, size_t buf_size)
{
    fake_link_t *f = (fake_link_t *)ctx;
    size_t count = f->rx_len - f->rx_pos;

    if (count > buf_size) {
        count = buf_size;
    }
    memcpy(buf, &f->rx[f->rx_pos], count);
    f->rx_pos += count;
    return count;
}

static bool fake_idle(void *ctx)
{
    fake_link_t *f = (fake_link_t *)ctx;
    return !f->wire_busy;
}

static void cancel_note(void *ctx, const irr_bus_completion_t *completion)
{
    (void)ctx;
    if (cancelled_count < CANCEL_CAPTURE_DEPTH) {
        cancelled[cancelled_count] = *completion;
    }
    cancelled_count++;
}

static void service_init(const irr_bus_service_config_t *cfg)
{
    irr_bus_service_init(&service, &master, cfg);
    irr_bus_service_set_cancel_notifier(&service, cancel_note, NULL);
}

void setUp(void)
{
    irr_bus_service_config_t cfg;

    memset(&fake, 0, sizeof(fake));
    link.ctx = &fake;
    link.tx = fake_tx;
    link.rx_available = fake_rx_available;
    link.rx_read = fake_rx_read;
    link.idle = fake_idle;

    irr_master_init(&master, &link, IRR_LINK_ADDR_MASTER);

    cfg.response_timeout_us = RESPONSE_TIMEOUT_US;
    cfg.send_timeout_us = SEND_TIMEOUT_US;
    cfg.turnaround_us = TURNAROUND_US;
    cfg.send_backoff_us = SEND_BACKOFF_US;
    cfg.rx_grace_us = RX_GRACE_US;
    cfg.send_retry_limit = SEND_RETRY_LIMIT;
    service_init(&cfg);

    memset(cancelled, 0, sizeof(cancelled));
    cancelled_count = 0u;
}

void tearDown(void) {}

static void complete_tx(void)
{
    fake.wire_busy = false;
}

static irr_bus_submit_result_t submit_to(irr_bus_class_t cls, uint8_t dst,
                                         irr_msg_type_t type,
                                         irr_msg_type_t expected, uint32_t tag)
{
    irr_bus_request_t request;

    memset(&request, 0, sizeof(request));
    request.cls = cls;
    request.dst = dst;
    request.msg.type = type;
    request.expected_type = expected;
    request.tag = tag;
    return irr_bus_service_submit(&service, &request);
}

static irr_bus_submit_result_t submit(irr_bus_class_t cls, irr_msg_type_t type,
                                      irr_msg_type_t expected, uint32_t tag)
{
    return submit_to(cls, DEV_ADDR, type, expected, tag);
}

static irr_bus_submit_result_t submit_poll(uint32_t tag)
{
    return submit(IRR_BUS_CLASS_POLL, IRR_MSG_PC_STATUS,
                  IRR_MSG_PC_STATUS_ACK, tag);
}

static irr_bus_submit_result_t submit_stop(uint32_t tag)
{
    return submit(IRR_BUS_CLASS_SAFETY, IRR_MSG_PC_STOP, IRR_MSG_COUNT, tag);
}

static size_t build_response(uint8_t *raw, irr_link_addr_t dst,
                             irr_link_addr_t src, uint16_t session, uint16_t seq,
                             irr_msg_type_t type)
{
    irr_msg_t msg;
    uint8_t payload[IRR_CODEC_MAX_SIZE];
    size_t plen = 0;
    irr_link_frame_t frame;
    size_t raw_len = 0;

    memset(&msg, 0, sizeof(msg));
    msg.type = type;
    TEST_ASSERT_EQUAL(IRR_CODEC_OK,
                      irr_msg_pack(&msg, payload, sizeof(payload), &plen));

    memset(&frame, 0, sizeof(frame));
    frame.dst = dst;
    frame.src = src;
    frame.session = session;
    frame.seq = seq;
    memcpy(frame.payload, payload, plen);
    frame.payload_len = (uint8_t)plen;

    TEST_ASSERT_EQUAL(IRR_LINK_OK,
                      irr_link_frame_pack(&frame, raw, IRR_LINK_FRAME_MAX,
                                          &raw_len));
    return raw_len;
}

static void inject_raw(const uint8_t *raw, size_t len)
{
    if (fake.rx_pos >= fake.rx_len) {
        fake.rx_pos = 0;
        fake.rx_len = 0;
    }
    TEST_ASSERT_TRUE(fake.rx_len + len <= sizeof(fake.rx));
    memcpy(&fake.rx[fake.rx_len], raw, len);
    fake.rx_len += len;
}

static void inject_response_to(irr_link_addr_t dst, irr_link_addr_t src,
                               uint16_t session, uint16_t seq,
                               irr_msg_type_t type)
{
    uint8_t raw[IRR_LINK_FRAME_MAX];
    size_t len = build_response(raw, dst, src, session, seq, type);
    inject_raw(raw, len);
}

static void inject_response(irr_link_addr_t src, uint16_t session, uint16_t seq,
                            irr_msg_type_t type)
{
    inject_response_to(master.addr, src, session, seq, type);
}

static void inject_partial_response(irr_link_addr_t src, uint16_t session,
                                    uint16_t seq, irr_msg_type_t type)
{
    uint8_t raw[IRR_LINK_FRAME_MAX];
    size_t len = build_response(raw, master.addr, src, session, seq, type);
    inject_raw(raw, len / 2u);
}

static irr_bus_event_t deliver(irr_time_us now_us, irr_bus_completion_t *out)
{
    irr_bus_event_t event = irr_bus_service_step(&service, now_us, out);
    if (event == IRR_BUS_EVENT_NONE) {
        event = irr_bus_service_step(&service, now_us, out);
    }
    return event;
}

static irr_msg_type_t sent_type(uint32_t index)
{
    irr_link_frame_t frame;
    irr_msg_t msg;

    TEST_ASSERT_TRUE(index < fake.tx_count);
    TEST_ASSERT_EQUAL(IRR_LINK_OK,
                      irr_link_frame_unpack(fake.tx[index], fake.tx_len[index],
                                            &frame));
    TEST_ASSERT_EQUAL(IRR_CODEC_OK,
                      irr_msg_unpack(frame.payload, frame.payload_len, &msg));
    return msg.type;
}

static void test_uart_one_frame_busy_holds_single_outstanding(void)
{
    irr_bus_completion_t out;

    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK, submit_poll(1u));
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 0, &out));
    TEST_ASSERT_EQUAL_UINT32(1u, fake.tx_count);
    TEST_ASSERT_EQUAL(IRR_BUS_TXN_WAIT_TX_COMPLETE, service.active.state);

    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK,
                      submit(IRR_BUS_CLASS_CONTROL, IRR_MSG_OPEN, IRR_MSG_COUNT,
                             2u));

    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 50, &out));
    TEST_ASSERT_EQUAL_UINT32(1u, fake.tx_count);

    complete_tx();
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 100, &out));
    TEST_ASSERT_EQUAL(IRR_BUS_TXN_WAIT_RESPONSE, service.active.state);
    TEST_ASSERT_EQUAL_INT64(100, service.active.tx_complete_us);
    TEST_ASSERT_EQUAL_UINT32(1u, fake.tx_count);

    inject_response(DEV_ADDR, service.active.token_session,
                    service.active.token_seq, IRR_MSG_PC_STATUS_ACK);
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_COMPLETE, deliver(250, &out));
    TEST_ASSERT_EQUAL_UINT32(1u, out.tag);
    TEST_ASSERT_TRUE(out.has_response);

    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 300, &out));
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 350, &out));
    TEST_ASSERT_EQUAL_UINT32(2u, fake.tx_count);
    TEST_ASSERT_EQUAL(IRR_BUS_TXN_WAIT_TX_COMPLETE, service.active.state);

    complete_tx();
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_COMPLETE,
                      irr_bus_service_step(&service, 400, &out));
    TEST_ASSERT_EQUAL_UINT32(2u, out.tag);
    TEST_ASSERT_FALSE(out.has_response);
    TEST_ASSERT_EQUAL(IRR_MSG_OPEN, sent_type(1u));
}

static void test_post_tx_turnaround_starts_at_observed_completion(void)
{
    irr_bus_completion_t out;

    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK,
                      submit(IRR_BUS_CLASS_CONTROL, IRR_MSG_OPEN, IRR_MSG_COUNT,
                             3u));
    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK,
                      submit(IRR_BUS_CLASS_CONTROL, IRR_MSG_CLOSE,
                             IRR_MSG_COUNT, 4u));

    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 0, &out));
    TEST_ASSERT_EQUAL_UINT32(1u, fake.tx_count);

    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 500, &out));
    TEST_ASSERT_EQUAL_UINT32(1u, fake.tx_count);

    complete_tx();
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_COMPLETE,
                      irr_bus_service_step(&service, 600, &out));
    TEST_ASSERT_EQUAL_UINT32(3u, out.tag);

    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 699, &out));
    TEST_ASSERT_EQUAL_UINT32(1u, fake.tx_count);

    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 700, &out));
    TEST_ASSERT_EQUAL_UINT32(2u, fake.tx_count);
    TEST_ASSERT_EQUAL(IRR_MSG_CLOSE, sent_type(1u));

    complete_tx();
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_COMPLETE,
                      irr_bus_service_step(&service, 800, &out));
    TEST_ASSERT_EQUAL_UINT32(4u, out.tag);
}

static void test_buffered_correlated_response_accepted_without_early_rejection(void)
{
    irr_bus_completion_t out;
    uint16_t session;
    uint16_t seq;

    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK, submit_poll(7u));
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 0, &out));
    session = service.active.token_session;
    seq = service.active.token_seq;
    complete_tx();
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 100, &out));

    inject_response(DEV_ADDR, session, seq, IRR_MSG_PC_STATUS_ACK);
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_COMPLETE, deliver(150, &out));
    TEST_ASSERT_EQUAL_UINT32(7u, out.tag);
    TEST_ASSERT_EQUAL_UINT16(session, out.session);
    TEST_ASSERT_EQUAL_UINT16(seq, out.seq);
    TEST_ASSERT_TRUE(out.has_response);
    TEST_ASSERT_EQUAL(IRR_MSG_PC_STATUS_ACK, out.response.type);
    TEST_ASSERT_EQUAL_UINT32(1u, service.responses_accepted);
    TEST_ASSERT_EQUAL_UINT32(0u, service.responses_rejected);
    TEST_ASSERT_TRUE(irr_bus_service_idle(&service));
}

static void test_response_buffered_before_tx_complete_observation_is_accepted(
    void)
{
    irr_bus_completion_t out;
    uint16_t session;
    uint16_t seq;

    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK, submit_poll(72u));
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 0, &out));
    session = service.active.token_session;
    seq = service.active.token_seq;
    TEST_ASSERT_EQUAL(IRR_BUS_TXN_WAIT_TX_COMPLETE, service.active.state);

    inject_response(DEV_ADDR, session, seq, IRR_MSG_PC_STATUS_ACK);
    complete_tx();
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_COMPLETE, deliver(100, &out));
    TEST_ASSERT_EQUAL_UINT32(72u, out.tag);
    TEST_ASSERT_EQUAL_UINT32(1u, service.responses_accepted);
    TEST_ASSERT_EQUAL_UINT32(0u, service.responses_rejected);
    TEST_ASSERT_TRUE(irr_bus_service_idle(&service));
}

static void test_mismatched_responses_do_not_satisfy(void)
{
    irr_bus_completion_t out;
    uint16_t session;
    uint16_t seq;

    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK, submit_poll(71u));
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 0, &out));
    session = service.active.token_session;
    seq = service.active.token_seq;
    complete_tx();
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 100, &out));

    inject_response(OTHER_ADDR, session, seq, IRR_MSG_PC_STATUS_ACK);
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE, deliver(250, &out));
    TEST_ASSERT_EQUAL_UINT32(1u, service.responses_wrong_source);

    inject_response(DEV_ADDR, (uint16_t)(session + 1u), seq,
                    IRR_MSG_PC_STATUS_ACK);
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE, deliver(260, &out));
    TEST_ASSERT_EQUAL_UINT32(1u, service.responses_wrong_token);

    inject_response(DEV_ADDR, session, (uint16_t)(seq + 1u),
                    IRR_MSG_PC_STATUS_ACK);
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE, deliver(270, &out));
    TEST_ASSERT_EQUAL_UINT32(2u, service.responses_wrong_token);

    inject_response(DEV_ADDR, session, seq, IRR_MSG_STATUS_ACK);
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE, deliver(280, &out));
    TEST_ASSERT_EQUAL_UINT32(1u, service.responses_wrong_type);

    inject_response(DEV_ADDR, session, seq, IRR_MSG_PC_STATUS_ACK);
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_COMPLETE, deliver(500, &out));
    TEST_ASSERT_EQUAL_UINT32(71u, out.tag);
    TEST_ASSERT_EQUAL_UINT32(1u, service.responses_accepted);
    TEST_ASSERT_EQUAL_UINT32(4u, service.responses_rejected);
    TEST_ASSERT_TRUE(irr_bus_service_idle(&service));
}

static void test_wrong_response_destination_is_rejected(void)
{
    irr_bus_completion_t out;
    uint16_t session;
    uint16_t seq;

    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK, submit_poll(70u));
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 0, &out));
    session = service.active.token_session;
    seq = service.active.token_seq;
    complete_tx();
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 100, &out));

    inject_response_to(OTHER_ADDR, DEV_ADDR, session, seq,
                       IRR_MSG_PC_STATUS_ACK);
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE, deliver(300, &out));
    TEST_ASSERT_EQUAL_UINT32(1u, service.responses_wrong_destination);
    TEST_ASSERT_EQUAL(IRR_BUS_TXN_WAIT_RESPONSE, service.active.state);

    inject_response(DEV_ADDR, session, seq, IRR_MSG_PC_STATUS_ACK);
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_COMPLETE, deliver(400, &out));
    TEST_ASSERT_EQUAL_UINT32(70u, out.tag);
}

static void test_buffered_response_wins_before_timeout(void)
{
    irr_bus_completion_t out;
    uint16_t session;
    uint16_t seq;

    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK, submit_poll(8u));
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 0, &out));
    session = service.active.token_session;
    seq = service.active.token_seq;
    complete_tx();
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 100, &out));

    inject_response(DEV_ADDR, session, seq, IRR_MSG_PC_STATUS_ACK);
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 1101, &out));
    TEST_ASSERT_EQUAL_UINT32(0u, service.timeouts);
    TEST_ASSERT_EQUAL_UINT32(1u, fake.tx_count);

    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_COMPLETE,
                      irr_bus_service_step(&service, 1101, &out));
    TEST_ASSERT_EQUAL_UINT32(8u, out.tag);
    TEST_ASSERT_EQUAL_UINT32(0u, service.timeouts);
    TEST_ASSERT_EQUAL_UINT32(1u, fake.tx_count);
}

static void test_response_timeout_is_terminal_without_retry(void)
{
    irr_bus_completion_t out;
    uint16_t session;
    uint16_t seq;

    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK, submit_poll(9u));
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 0, &out));
    session = service.active.token_session;
    seq = service.active.token_seq;
    complete_tx();
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 100, &out));

    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 1099, &out));
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_TIMEOUT,
                      irr_bus_service_step(&service, 1100, &out));
    TEST_ASSERT_EQUAL_UINT32(9u, out.tag);
    TEST_ASSERT_EQUAL_UINT32(1u, out.attempts);
    TEST_ASSERT_EQUAL_UINT32(1u, service.timeouts);
    TEST_ASSERT_EQUAL_UINT32(1u, fake.tx_count);
    TEST_ASSERT_TRUE(irr_bus_service_idle(&service));

    inject_response(DEV_ADDR, session, seq, IRR_MSG_PC_STATUS_ACK);
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE, deliver(1101, &out));
    TEST_ASSERT_EQUAL_UINT32(1u, service.responses_unsolicited);
    TEST_ASSERT_EQUAL_UINT32(1u, fake.tx_count);
}

static void test_partial_rx_grace_is_bounded(void)
{
    irr_bus_completion_t out;
    uint16_t session;
    uint16_t seq;

    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK, submit_poll(10u));
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 0, &out));
    session = service.active.token_session;
    seq = service.active.token_seq;
    complete_tx();
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 100, &out));

    inject_partial_response(DEV_ADDR, session, seq, IRR_MSG_PC_STATUS_ACK);
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 1100, &out));
    TEST_ASSERT_EQUAL_UINT32(0u, service.timeouts);
    TEST_ASSERT_TRUE(service.active.grace_deadline_us > 1100);

    inject_partial_response(DEV_ADDR, session, seq, IRR_MSG_PC_STATUS_ACK);
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 1200, &out));
    TEST_ASSERT_EQUAL_UINT32(0u, service.timeouts);

    inject_partial_response(DEV_ADDR, session, seq, IRR_MSG_PC_STATUS_ACK);
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_TIMEOUT,
                      irr_bus_service_step(&service, 1300, &out));
    TEST_ASSERT_EQUAL_UINT32(1u, service.timeouts);
    TEST_ASSERT_EQUAL_UINT32(1u, fake.tx_count);
    TEST_ASSERT_EQUAL_UINT32(0u, (uint32_t)master.parser.len);
}

static void test_partial_rx_grace_starts_at_timeout_deadline(void)
{
    irr_bus_completion_t out;
    uint16_t session;
    uint16_t seq;

    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK, submit_poll(17u));
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 0, &out));
    session = service.active.token_session;
    seq = service.active.token_seq;
    complete_tx();
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 100, &out));

    inject_partial_response(DEV_ADDR, session, seq, IRR_MSG_PC_STATUS_ACK);
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_TIMEOUT,
                      irr_bus_service_step(&service, 2000, &out));
    TEST_ASSERT_EQUAL_UINT32(17u, out.tag);
    TEST_ASSERT_EQUAL_UINT32(1u, service.timeouts);
    TEST_ASSERT_EQUAL_UINT32(0u, (uint32_t)master.parser.len);
}

static void test_busy_send_wait_is_bounded(void)
{
    irr_bus_completion_t out;
    irr_bus_service_config_t cfg;

    cfg.response_timeout_us = RESPONSE_TIMEOUT_US;
    cfg.send_timeout_us = 500;
    cfg.turnaround_us = TURNAROUND_US;
    cfg.send_backoff_us = SEND_BACKOFF_US;
    cfg.rx_grace_us = RX_GRACE_US;
    cfg.send_retry_limit = SEND_RETRY_LIMIT;
    service_init(&cfg);

    fake.wire_busy = true;
    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK,
                      submit(IRR_BUS_CLASS_CONTROL, IRR_MSG_OPEN, IRR_MSG_COUNT,
                             11u));

    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 0, &out));
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 499, &out));
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_SEND_FAILED,
                      irr_bus_service_step(&service, 500, &out));
    TEST_ASSERT_EQUAL_UINT32(11u, out.tag);
    TEST_ASSERT_EQUAL_UINT32(1u, service.send_timeouts);
    TEST_ASSERT_EQUAL_UINT32(0u, fake.tx_count);
    TEST_ASSERT_TRUE(irr_bus_service_idle(&service));
}

static void test_tx_complete_wait_is_bounded(void)
{
    irr_bus_completion_t out;

    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK,
                      submit(IRR_BUS_CLASS_CONTROL, IRR_MSG_OPEN, IRR_MSG_COUNT,
                             15u));
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 0, &out));
    TEST_ASSERT_EQUAL(IRR_BUS_TXN_WAIT_TX_COMPLETE, service.active.state);
    TEST_ASSERT_EQUAL_UINT32(1u, fake.tx_count);

    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 4999, &out));
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_SEND_UNCERTAIN,
                      irr_bus_service_step(&service, 5000, &out));
    TEST_ASSERT_EQUAL_UINT32(15u, out.tag);
    TEST_ASSERT_EQUAL_UINT32(1u, service.send_timeouts);
    TEST_ASSERT_TRUE(service.tx_settle_pending);
    TEST_ASSERT_FALSE(irr_bus_service_idle(&service));

    complete_tx();
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 5100, &out));
    TEST_ASSERT_FALSE(service.tx_settle_pending);
    TEST_ASSERT_EQUAL_INT64(5200, service.not_before_us);
    TEST_ASSERT_TRUE(irr_bus_service_idle(&service));
}

static void test_zero_byte_send_failures_retry_bounded(void)
{
    irr_bus_completion_t out;

    fake.tx_mode = TX_REJECT;
    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK,
                      submit(IRR_BUS_CLASS_CONTROL, IRR_MSG_CLOSE, IRR_MSG_COUNT,
                             12u));

    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 0, &out));
    TEST_ASSERT_EQUAL_UINT32(1u, service.send_failures);
    TEST_ASSERT_EQUAL_UINT32(0u, fake.tx_count);
    TEST_ASSERT_EQUAL(IRR_BUS_TXN_WAIT_SEND, service.active.state);

    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 25, &out));
    TEST_ASSERT_EQUAL_UINT32(1u, service.send_failures);

    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_SEND_FAILED,
                      irr_bus_service_step(&service, 50, &out));
    TEST_ASSERT_EQUAL_UINT32(12u, out.tag);
    TEST_ASSERT_EQUAL_UINT32(2u, service.send_failures);
    TEST_ASSERT_EQUAL_UINT32(2u, fake.tx_calls);

    fake.tx_mode = TX_ACCEPT;
    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK,
                      submit(IRR_BUS_CLASS_CONTROL, IRR_MSG_OPEN, IRR_MSG_COUNT,
                             13u));
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 50, &out));
    complete_tx();
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_COMPLETE,
                      irr_bus_service_step(&service, 150, &out));
    TEST_ASSERT_EQUAL_UINT32(13u, out.tag);
}

static void test_partial_transmit_is_uncertain_not_rejected(void)
{
    irr_bus_completion_t out;

    fake.tx_mode = TX_PARTIAL;
    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK,
                      submit(IRR_BUS_CLASS_CONTROL, IRR_MSG_PC_STOP,
                             IRR_MSG_COUNT, 14u));
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_SEND_UNCERTAIN,
                      irr_bus_service_step(&service, 0, &out));
    TEST_ASSERT_EQUAL_UINT32(14u, out.tag);
    TEST_ASSERT_EQUAL_UINT32(1u, fake.tx_calls);
    TEST_ASSERT_EQUAL_UINT32(1u, service.send_failures);
    TEST_ASSERT_TRUE(service.tx_settle_pending);
    TEST_ASSERT_EQUAL_UINT16(1u, master.tx_seq);

    complete_tx();
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 50, &out));
    TEST_ASSERT_FALSE(service.tx_settle_pending);
    TEST_ASSERT_EQUAL_INT64(150, service.not_before_us);
}

static void test_unsettled_uncertain_tx_latches_bus_fault(void)
{
    irr_bus_completion_t out;
    irr_bus_service_config_t cfg;

    cfg.response_timeout_us = RESPONSE_TIMEOUT_US;
    cfg.send_timeout_us = 500;
    cfg.turnaround_us = TURNAROUND_US;
    cfg.send_backoff_us = SEND_BACKOFF_US;
    cfg.rx_grace_us = RX_GRACE_US;
    cfg.send_retry_limit = SEND_RETRY_LIMIT;
    service_init(&cfg);

    fake.tx_mode = TX_PARTIAL;
    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK,
                      submit(IRR_BUS_CLASS_CONTROL, IRR_MSG_PC_STOP,
                             IRR_MSG_COUNT, 16u));
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_SEND_UNCERTAIN,
                      irr_bus_service_step(&service, 0, &out));

    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 499, &out));
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_BUS_FAULT,
                      irr_bus_service_step(&service, 500, &out));
    TEST_ASSERT_EQUAL(IRR_BUS_FAULT_TX_SETTLE_TIMEOUT, out.fault_reason);
    TEST_ASSERT_TRUE(irr_bus_service_faulted(&service));
    TEST_ASSERT_EQUAL(IRR_BUS_FAULT_TX_SETTLE_TIMEOUT,
                      service.fault_reason);
    TEST_ASSERT_FALSE(irr_bus_service_idle(&service));
    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_FAULT,
                      submit(IRR_BUS_CLASS_SAFETY, IRR_MSG_PC_STOP,
                             IRR_MSG_COUNT, 17u));
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 600, &out));
}

static void test_stop_cancels_older_work_and_notifies(void)
{
    irr_bus_completion_t out;
    uint16_t poll_session;
    uint16_t poll_seq;

    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK, submit_poll(21u));
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 0, &out));
    poll_session = service.active.token_session;
    poll_seq = service.active.token_seq;
    complete_tx();
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 100, &out));

    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK,
                      submit(IRR_BUS_CLASS_CONTROL, IRR_MSG_PC_RENEW,
                             IRR_MSG_COUNT, 22u));
    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK, submit_poll(23u));
    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK, submit_stop(24u));

    TEST_ASSERT_EQUAL_UINT32(1u, service.preempted);
    TEST_ASSERT_EQUAL_UINT32(2u, service.purged);
    TEST_ASSERT_EQUAL_UINT32(3u, cancelled_count);
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_CANCELLED, cancelled[0].event);
    TEST_ASSERT_EQUAL(IRR_BUS_CANCEL_PREEMPTED, cancelled[0].cancel_reason);
    TEST_ASSERT_EQUAL_UINT32(21u, cancelled[0].tag);
    TEST_ASSERT_EQUAL_UINT16(poll_session, cancelled[0].session);
    TEST_ASSERT_EQUAL_UINT16(poll_seq, cancelled[0].seq);
    TEST_ASSERT_EQUAL_UINT32(1u, cancelled[0].attempts);
    TEST_ASSERT_EQUAL(IRR_BUS_CANCEL_SAFETY_PURGE,
                      cancelled[1].cancel_reason);
    TEST_ASSERT_EQUAL_UINT32(22u, cancelled[1].tag);
    TEST_ASSERT_EQUAL(IRR_BUS_CANCEL_SAFETY_PURGE,
                      cancelled[2].cancel_reason);
    TEST_ASSERT_EQUAL_UINT32(23u, cancelled[2].tag);
    TEST_ASSERT_EQUAL_UINT8(1u, irr_bus_service_queued(&service));
    TEST_ASSERT_EQUAL_INT64(1200, service.quiet_until_us);

    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 1199, &out));
    TEST_ASSERT_EQUAL_UINT32(1u, fake.tx_count);

    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 1200, &out));
    TEST_ASSERT_EQUAL_UINT32(2u, fake.tx_count);
    TEST_ASSERT_EQUAL(IRR_MSG_PC_STOP, sent_type(1u));

    complete_tx();
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_COMPLETE,
                      irr_bus_service_step(&service, 1300, &out));
    TEST_ASSERT_EQUAL_UINT32(24u, out.tag);
    TEST_ASSERT_EQUAL(IRR_BUS_CLASS_SAFETY, out.cls);

    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK,
                      submit(IRR_BUS_CLASS_CONTROL, IRR_MSG_OPEN, IRR_MSG_COUNT,
                             25u));
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 1399, &out));
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 1400, &out));
    TEST_ASSERT_EQUAL_UINT32(3u, fake.tx_count);
    TEST_ASSERT_EQUAL(IRR_MSG_OPEN, sent_type(2u));

    complete_tx();
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_COMPLETE,
                      irr_bus_service_step(&service, 1500, &out));
    TEST_ASSERT_EQUAL_UINT32(25u, out.tag);

    inject_response(DEV_ADDR, poll_session, poll_seq, IRR_MSG_PC_STATUS_ACK);
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE, deliver(1600, &out));
    TEST_ASSERT_EQUAL_UINT32(1u, service.responses_unsolicited);
    TEST_ASSERT_TRUE(irr_bus_service_idle(&service));
}

static void test_safety_without_notifier_fails_closed(void)
{
    irr_bus_completion_t out;

    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK, submit_poll(31u));
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 0, &out));
    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK,
                      submit(IRR_BUS_CLASS_CONTROL, IRR_MSG_OPEN, IRR_MSG_COUNT,
                             32u));

    irr_bus_service_set_cancel_notifier(&service, NULL, NULL);
    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_NO_NOTIFIER, submit_stop(33u));
    TEST_ASSERT_EQUAL(IRR_BUS_TXN_WAIT_TX_COMPLETE, service.active.state);
    TEST_ASSERT_EQUAL_UINT32(1u, service.queue_count);
    TEST_ASSERT_EQUAL_UINT32(0u, cancelled_count);
    TEST_ASSERT_EQUAL_UINT32(0u, service.preempted);

    irr_bus_service_set_cancel_notifier(&service, cancel_note, NULL);
    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK, submit_stop(33u));
    TEST_ASSERT_EQUAL_UINT32(1u, service.preempted);
    TEST_ASSERT_EQUAL_UINT32(1u, service.purged);
    TEST_ASSERT_EQUAL_UINT32(2u, cancelled_count);
}

static void test_preemption_observes_tx_complete_turnaround(void)
{
    irr_bus_completion_t out;

    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK, submit_poll(41u));
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 0, &out));
    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK, submit_stop(42u));
    TEST_ASSERT_EQUAL_UINT32(1u, service.preempted);
    TEST_ASSERT_TRUE(service.tx_settle_pending);

    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 50, &out));
    TEST_ASSERT_EQUAL_UINT32(1u, fake.tx_count);

    complete_tx();
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 100, &out));
    TEST_ASSERT_EQUAL_UINT32(1u, fake.tx_count);
    TEST_ASSERT_EQUAL_INT64(1200, service.quiet_until_us);

    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 1199, &out));
    TEST_ASSERT_EQUAL_UINT32(1u, fake.tx_count);

    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 1200, &out));
    TEST_ASSERT_EQUAL_UINT32(2u, fake.tx_count);
    TEST_ASSERT_EQUAL(IRR_MSG_PC_STOP, sent_type(1u));

    complete_tx();
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_COMPLETE,
                      irr_bus_service_step(&service, 1300, &out));
    TEST_ASSERT_EQUAL_UINT32(42u, out.tag);
}

static void test_preemption_window_extends_safety_send_deadline(void)
{
    irr_bus_completion_t out;
    irr_bus_service_config_t cfg;

    cfg.response_timeout_us = RESPONSE_TIMEOUT_US;
    cfg.send_timeout_us = 500;
    cfg.turnaround_us = TURNAROUND_US;
    cfg.send_backoff_us = SEND_BACKOFF_US;
    cfg.rx_grace_us = RX_GRACE_US;
    cfg.send_retry_limit = SEND_RETRY_LIMIT;
    service_init(&cfg);

    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK, submit_poll(43u));
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 0, &out));
    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK, submit_stop(44u));

    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 50, &out));
    complete_tx();
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 100, &out));
    TEST_ASSERT_EQUAL_INT64(1200, service.quiet_until_us);
    TEST_ASSERT_TRUE(service.active.wait_deadline_us > 1200);

    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 1199, &out));
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE,
                      irr_bus_service_step(&service, 1200, &out));
    TEST_ASSERT_EQUAL_UINT32(2u, fake.tx_count);
    TEST_ASSERT_EQUAL(IRR_MSG_PC_STOP, sent_type(1u));

    complete_tx();
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_COMPLETE,
                      irr_bus_service_step(&service, 1300, &out));
    TEST_ASSERT_EQUAL_UINT32(44u, out.tag);
}

static void test_queue_is_bounded_and_safety_purges_ordinary(void)
{
    uint32_t i;

    for (i = 0u; i < IRR_BUS_SERVICE_QUEUE_DEPTH; i++) {
        TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK, submit_poll(100u + i));
    }
    TEST_ASSERT_EQUAL_UINT8(IRR_BUS_SERVICE_QUEUE_DEPTH,
                            irr_bus_service_queued(&service));
    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_FULL, submit_poll(200u));
    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_FULL,
                      submit(IRR_BUS_CLASS_CONTROL, IRR_MSG_OPEN, IRR_MSG_COUNT,
                             201u));

    cancelled_count = 0u;
    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK, submit_stop(202u));
    TEST_ASSERT_EQUAL_UINT8(1u, irr_bus_service_queued(&service));
    TEST_ASSERT_EQUAL_UINT32(IRR_BUS_SERVICE_QUEUE_DEPTH, service.purged);
    TEST_ASSERT_EQUAL_UINT32(IRR_BUS_SERVICE_QUEUE_DEPTH, cancelled_count);
    TEST_ASSERT_EQUAL(IRR_BUS_CLASS_SAFETY, service.queue[0].cls);
    TEST_ASSERT_EQUAL_UINT32(202u, service.queue[0].tag);
    for (i = 0u; i < cancelled_count; i++) {
        TEST_ASSERT_EQUAL(IRR_BUS_CANCEL_SAFETY_PURGE,
                          cancelled[i].cancel_reason);
    }

    for (i = 1u; i < IRR_BUS_SERVICE_QUEUE_DEPTH; i++) {
        TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK, submit_stop(300u + i));
    }
    TEST_ASSERT_EQUAL_UINT8(IRR_BUS_SERVICE_QUEUE_DEPTH,
                            irr_bus_service_queued(&service));
    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_FULL, submit_stop(399u));
}

static void test_invalid_addresses_and_request_validation(void)
{
    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_INVALID,
                      submit_to(IRR_BUS_CLASS_POLL, IRR_LINK_ADDR_BROADCAST,
                                IRR_MSG_PC_STATUS, IRR_MSG_PC_STATUS_ACK, 1u));
    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_INVALID,
                      submit_to(IRR_BUS_CLASS_POLL, IRR_LINK_ADDR_MASTER,
                                IRR_MSG_PC_STATUS, IRR_MSG_PC_STATUS_ACK, 2u));
    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_INVALID,
                      submit_to(IRR_BUS_CLASS_POLL,
                                (irr_link_addr_t)(IRR_LINK_ADDR_MAX + 1u),
                                IRR_MSG_PC_STATUS, IRR_MSG_PC_STATUS_ACK, 3u));
    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK,
                      submit_to(IRR_BUS_CLASS_POLL, IRR_LINK_ADDR_MAX,
                                IRR_MSG_PC_STATUS, IRR_MSG_PC_STATUS_ACK, 4u));

    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_INVALID,
                      submit((irr_bus_class_t)99, IRR_MSG_STATUS,
                             IRR_MSG_STATUS_ACK, 5u));
    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_INVALID,
                      submit(IRR_BUS_CLASS_POLL, IRR_MSG_COUNT,
                             IRR_MSG_STATUS_ACK, 6u));
    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_INVALID,
                      irr_bus_service_submit(&service, NULL));
}

static void test_defaults_and_config_clamps(void)
{
    irr_bus_service_config_t cfg;

    irr_bus_service_config_default(&cfg);
    TEST_ASSERT_EQUAL_INT64(IRR_BUS_SERVICE_DEFAULT_RESPONSE_TIMEOUT_US,
                            cfg.response_timeout_us);
    TEST_ASSERT_EQUAL_INT64(IRR_BUS_SERVICE_DEFAULT_SEND_TIMEOUT_US,
                            cfg.send_timeout_us);
    TEST_ASSERT_EQUAL_INT64(IRR_BUS_SERVICE_DEFAULT_TURNAROUND_US,
                            cfg.turnaround_us);
    TEST_ASSERT_EQUAL_INT64(IRR_BUS_SERVICE_DEFAULT_SEND_BACKOFF_US,
                            cfg.send_backoff_us);
    TEST_ASSERT_EQUAL_INT64(IRR_BUS_SERVICE_DEFAULT_RX_GRACE_US,
                            cfg.rx_grace_us);
    TEST_ASSERT_EQUAL_UINT32(IRR_BUS_SERVICE_DEFAULT_SEND_RETRY_LIMIT,
                             cfg.send_retry_limit);

    cfg.response_timeout_us = IRR_TIME_NEVER;
    cfg.send_timeout_us = IRR_TIME_NEVER;
    cfg.turnaround_us = IRR_TIME_NEVER;
    cfg.send_backoff_us = IRR_TIME_NEVER;
    cfg.rx_grace_us = IRR_TIME_NEVER;
    cfg.send_retry_limit = UINT32_MAX;
    service_init(&cfg);
    TEST_ASSERT_EQUAL_INT64(IRR_BUS_SERVICE_MAX_WAIT_US,
                            service.config.response_timeout_us);
    TEST_ASSERT_EQUAL_INT64(IRR_BUS_SERVICE_MAX_WAIT_US,
                            service.config.send_timeout_us);
    TEST_ASSERT_EQUAL_INT64(IRR_BUS_SERVICE_MAX_WAIT_US,
                            service.config.turnaround_us);
    TEST_ASSERT_EQUAL_INT64(IRR_BUS_SERVICE_MAX_WAIT_US,
                            service.config.send_backoff_us);
    TEST_ASSERT_EQUAL_INT64(IRR_BUS_SERVICE_MAX_WAIT_US,
                            service.config.rx_grace_us);
    TEST_ASSERT_EQUAL_UINT32(IRR_BUS_SERVICE_MAX_SEND_RETRY_LIMIT,
                             service.config.send_retry_limit);

    cfg.response_timeout_us = -1;
    cfg.send_timeout_us = -1;
    cfg.turnaround_us = -1;
    cfg.send_backoff_us = -1;
    cfg.rx_grace_us = -1;
    cfg.send_retry_limit = 0u;
    service_init(&cfg);
    TEST_ASSERT_EQUAL_INT64(IRR_BUS_SERVICE_DEFAULT_RESPONSE_TIMEOUT_US,
                            service.config.response_timeout_us);
    TEST_ASSERT_EQUAL_INT64(IRR_BUS_SERVICE_DEFAULT_SEND_TIMEOUT_US,
                            service.config.send_timeout_us);
    TEST_ASSERT_EQUAL_INT64(IRR_BUS_SERVICE_DEFAULT_TURNAROUND_US,
                            service.config.turnaround_us);
    TEST_ASSERT_EQUAL_INT64(IRR_BUS_SERVICE_DEFAULT_SEND_BACKOFF_US,
                            service.config.send_backoff_us);
    TEST_ASSERT_EQUAL_INT64(IRR_BUS_SERVICE_DEFAULT_RX_GRACE_US,
                            service.config.rx_grace_us);
    TEST_ASSERT_EQUAL_UINT32(0u, service.config.send_retry_limit);
    TEST_ASSERT_TRUE(irr_bus_service_idle(&service));
}

static void inject_message(const irr_msg_t *msg)
{
    irr_link_frame_t frame = {0};
    frame.dst = master.addr;
    frame.src = DEV_ADDR;
    frame.session = service.active.token_session;
    frame.seq = service.active.token_seq;
    size_t len = 0, raw_len = 0;
    uint8_t raw[IRR_LINK_FRAME_MAX];
    TEST_ASSERT_EQUAL(IRR_CODEC_OK,
        irr_msg_pack(msg, frame.payload, sizeof(frame.payload), &len));
    frame.payload_len = (uint8_t)len;
    TEST_ASSERT_EQUAL(IRR_LINK_OK,
        irr_link_frame_pack(&frame, raw, sizeof(raw), &raw_len));
    inject_raw(raw, raw_len);
}

static void test_status_operation_correlation_for_both_node_roles(void)
{
    for (unsigned role = 0; role < 2; ++role) {
        setUp();
        irr_bus_request_t request = {0};
        request.dst = DEV_ADDR;
        request.cls = IRR_BUS_CLASS_POLL;
        request.msg.type = role ? IRR_MSG_PC_STATUS : IRR_MSG_STATUS;
        request.expected_type = role ? IRR_MSG_PC_STATUS_ACK : IRR_MSG_STATUS_ACK;
        request.match_operation = true;
        request.operation_id = 42;
        TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK, irr_bus_service_submit(&service, &request));
        irr_bus_completion_t out;
        (void)irr_bus_service_step(&service, 0, &out);
        complete_tx();
        (void)irr_bus_service_step(&service, 1, &out);
        irr_msg_t response = {0};
        response.type = request.expected_type;
        if (role) response.u.pc_status_ack.operation_id = 41;
        else response.u.status_ack.operation_id = 41;
        inject_message(&response);
        TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE, deliver(200, &out));
        TEST_ASSERT_EQUAL_UINT32(1, service.responses_wrong_operation);
        if (role) response.u.pc_status_ack.operation_id = 42;
        else response.u.status_ack.operation_id = 42;
        inject_message(&response);
        TEST_ASSERT_EQUAL(IRR_BUS_EVENT_COMPLETE, deliver(201, &out));
    }
}

static void test_command_result_requires_command_and_scoped_operation(void)
{
    irr_bus_request_t request = {0};
    request.dst = DEV_ADDR;
    request.cls = IRR_BUS_CLASS_CONTROL;
    request.msg.type = IRR_MSG_VC_RENEW;
    request.msg.u.vc_renew.operation_id = 42;
    request.expected_type = IRR_MSG_COMMAND_RESULT;
    TEST_ASSERT_EQUAL(IRR_BUS_SUBMIT_OK, irr_bus_service_submit(&service, &request));
    irr_bus_completion_t out;
    (void)irr_bus_service_step(&service, 0, &out);
    complete_tx();
    (void)irr_bus_service_step(&service, 1, &out);
    irr_msg_t response = { .type = IRR_MSG_COMMAND_RESULT };
    response.u.command_result.command = IRR_MSG_CLOSE;
    response.u.command_result.operation_id = 42;
    inject_message(&response);
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE, deliver(200, &out));
    response.u.command_result.command = IRR_MSG_VC_RENEW;
    response.u.command_result.operation_id = 41;
    inject_message(&response);
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_NONE, deliver(201, &out));
    response.u.command_result.operation_id = 42;
    response.u.command_result.result = IRR_COMMAND_RESULT_DUPLICATE;
    inject_message(&response);
    TEST_ASSERT_EQUAL(IRR_BUS_EVENT_COMPLETE, deliver(202, &out));
    TEST_ASSERT_EQUAL(IRR_COMMAND_RESULT_DUPLICATE, out.response.u.command_result.result);
    TEST_ASSERT_EQUAL_UINT32(2, service.responses_wrong_operation);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_uart_one_frame_busy_holds_single_outstanding);
    RUN_TEST(test_post_tx_turnaround_starts_at_observed_completion);
    RUN_TEST(test_buffered_correlated_response_accepted_without_early_rejection);
    RUN_TEST(test_response_buffered_before_tx_complete_observation_is_accepted);
    RUN_TEST(test_mismatched_responses_do_not_satisfy);
    RUN_TEST(test_wrong_response_destination_is_rejected);
    RUN_TEST(test_buffered_response_wins_before_timeout);
    RUN_TEST(test_response_timeout_is_terminal_without_retry);
    RUN_TEST(test_partial_rx_grace_is_bounded);
    RUN_TEST(test_partial_rx_grace_starts_at_timeout_deadline);
    RUN_TEST(test_busy_send_wait_is_bounded);
    RUN_TEST(test_tx_complete_wait_is_bounded);
    RUN_TEST(test_zero_byte_send_failures_retry_bounded);
    RUN_TEST(test_partial_transmit_is_uncertain_not_rejected);
    RUN_TEST(test_unsettled_uncertain_tx_latches_bus_fault);
    RUN_TEST(test_stop_cancels_older_work_and_notifies);
    RUN_TEST(test_safety_without_notifier_fails_closed);
    RUN_TEST(test_preemption_observes_tx_complete_turnaround);
    RUN_TEST(test_preemption_window_extends_safety_send_deadline);
    RUN_TEST(test_queue_is_bounded_and_safety_purges_ordinary);
    RUN_TEST(test_invalid_addresses_and_request_validation);
    RUN_TEST(test_defaults_and_config_clamps);
    RUN_TEST(test_status_operation_correlation_for_both_node_roles);
    RUN_TEST(test_command_result_requires_command_and_scoped_operation);
    return UNITY_END();
}
