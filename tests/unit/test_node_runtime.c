// Requirements: COM-T-008
#include "unity.h"

#include <string.h>

#include "controllers/pc/pc_controller.h"
#include "controllers/pc/pc_node.h"
#include "controllers/vc/vc_controller.h"
#include "controllers/vc/vc_node.h"
#include "shared/comm/bus_byte_link.h"
#include "shared/comm/codec.h"
#include "shared/comm/link.h"
#include "shared/comm/message.h"
#include "shared/comm/node_runtime.h"
#include "shared/comm/transport.h"

#define VC_ADDR ((uint8_t)1u)
#define BYTE_US 100

static irr_bus_t bus;
static irr_node_t node;
static irr_byte_link_t link;
static irr_bus_byte_link_ctx_t link_ctx;
static irr_vc_t vc;
static irr_vc_node_ctx_t vc_ctx;
static irr_vc_outputs_t vc_out;
static irr_time_us now_us;
static uint16_t master_seq;
static irr_msg_t got;
static irr_msg_type_t expected_type;

void setUp(void)
{
    memset(&bus, 0, sizeof(bus));
    irr_bus_init(&bus);
    (void)irr_bus_add_node(&bus, IRR_LINK_ADDR_MASTER);
    (void)irr_bus_add_node(&bus, VC_ADDR);

    irr_vc_config_t cfg;
    irr_vc_config_default(&cfg);
    irr_vc_init(&vc, &cfg);
    irr_vc_boot(&vc, VC_ADDR, 0u);

    memset(&vc_ctx, 0, sizeof(vc_ctx));
    vc_ctx.core = &vc;
    vc_ctx.serial = 0x00000001u;
    vc_ctx.lease_us = 1000000u;

    irr_bus_byte_link_init(&link, &link_ctx, &bus, VC_ADDR);
    irr_node_init(&node, &link, VC_ADDR, irr_vc_node_apply, &vc_ctx);

    memset(&vc_out, 0, sizeof(vc_out));
    now_us = 0;
    master_seq = 0u;
    memset(&got, 0, sizeof(got));
    expected_type = IRR_MSG_COUNT;
}

void tearDown(void) {}

static void master_send(irr_msg_type_t type, uint8_t dst)
{
    irr_msg_t msg;
    uint8_t payload[IRR_CODEC_MAX_SIZE];
    size_t plen = 0;
    irr_link_frame_t f;
    uint8_t frame[IRR_LINK_FRAME_MAX];
    size_t flen = 0;

    memset(&msg, 0, sizeof(msg));
    msg.type = type;
    if (type == IRR_MSG_OPEN) {
        msg.u.vc_open.operation_id = 1u;
        msg.u.vc_open.lease_us = 1000000u;
        msg.u.vc_open.max_total_us = 1000000u;
    } else if (type == IRR_MSG_CLOSE) {
        msg.u.vc_close.operation_id = 1u;
    }
    TEST_ASSERT_EQUAL(IRR_CODEC_OK, irr_msg_pack(&msg, payload, sizeof(payload), &plen));

    memset(&f, 0, sizeof(f));
    f.dst = dst;
    f.src = IRR_LINK_ADDR_MASTER;
    f.session = 1u;
    f.seq = ++master_seq;
    memcpy(f.payload, payload, plen);
    f.payload_len = (uint8_t)plen;

    TEST_ASSERT_EQUAL(IRR_LINK_OK,
                      irr_link_frame_pack(&f, frame, sizeof(frame), &flen));
    TEST_ASSERT_TRUE(irr_bus_send(&bus, IRR_LINK_ADDR_MASTER, frame, (uint8_t)flen));
}

static bool master_receive(irr_msg_t *out)
{
    irr_bus_node_t *m = irr_bus_node(&bus, IRR_LINK_ADDR_MASTER);
    irr_link_frame_t f;

    if (m == NULL || m->rx_state != IRR_BUS_RX_FRAME) {
        return false;
    }
    if (irr_link_frame_unpack(m->rx_buf, m->rx_len, &f) != IRR_LINK_OK) {
        m->rx_state = IRR_BUS_RX_IDLE;
        return false;
    }
    TEST_ASSERT_EQUAL_UINT8(IRR_LINK_ADDR_MASTER, f.dst);
    TEST_ASSERT_EQUAL_UINT8(VC_ADDR, f.src);
    TEST_ASSERT_EQUAL_UINT16(1u, f.session);
    TEST_ASSERT_EQUAL_UINT16(master_seq, f.seq);
    if (out != NULL) {
        (void)irr_msg_unpack(f.payload, f.payload_len, out);
    }
    m->rx_state = IRR_BUS_RX_IDLE;
    return true;
}

static void step_vc(void)
{
    bool energized = (vc.state == IRR_VC_STATE_OPENING ||
                      vc.state == IRR_VC_STATE_OPEN);
    irr_vc_inputs_t in;

    memset(&in, 0, sizeof(in));
    in.feedback_supported = true;
    in.open_feedback = energized;
    in.closed_feedback = !energized;
    in.coil_current_ma.value = energized ? 200 : 0;
    in.coil_current_ma.quality = IRR_QUALITY_VALID;
    in.coil_current_ma.timestamp_us = now_us;
    in.coil_ok = true;
    in.supply_mv.value = 5000;
    in.supply_mv.quality = IRR_QUALITY_VALID;
    in.supply_mv.timestamp_us = now_us;
    in.supply_ok = true;
    in.now_us = now_us;
    irr_vc_step(&vc, &in, &vc_out);
}

typedef bool (*done_fn)(void);

static void run_steps(int n)
{
    int i;
    for (i = 0; i < n; i++) {
        irr_bus_step(&bus);
        irr_node_tick(&node, now_us);
        step_vc();
        now_us += BYTE_US;
    }
}

static void drive(done_fn done, int max_steps)
{
    int i;
    for (i = 0; i < max_steps; i++) {
        irr_bus_step(&bus);
        irr_node_tick(&node, now_us);
        step_vc();
        now_us += BYTE_US;
        if (done()) {
            /* TX completion is not the idle beat separating bus frames. */
            run_steps(1);
            return;
        }
    }
    TEST_FAIL_MESSAGE("drive: predicate never satisfied");
}

static bool got_expected(void)
{
    irr_msg_t m;
    if (!master_receive(&m)) {
        return false;
    }
    if (m.type != expected_type) {
        return false;
    }
    got = m;
    return true;
}

static bool valve_open_done(void)
{
    return vc_out.valve_open && vc.state == IRR_VC_STATE_OPEN &&
           !node.pending && irr_bus_idle(&bus);
}

static bool valve_closed_done(void)
{
    return !vc_out.valve_open && vc.state == IRR_VC_STATE_IDLE &&
           !node.pending && irr_bus_idle(&bus);
}

static void test_hello_ack(void)
{
    master_send(IRR_MSG_HELLO, IRR_LINK_ADDR_BROADCAST);
    expected_type = IRR_MSG_HELLO_ACK;
    drive(got_expected, 500);

    TEST_ASSERT_EQUAL_UINT32(0x00000001u, got.u.hello_ack.serial);
    TEST_ASSERT_EQUAL_UINT8(IRR_DEV_ROLE_VC, got.u.hello_ack.role);
}

static void assert_command_result(irr_msg_type_t command)
{
    irr_msg_t ack;
    TEST_ASSERT_TRUE(master_receive(&ack));
    TEST_ASSERT_EQUAL(IRR_MSG_COMMAND_RESULT, ack.type);
    TEST_ASSERT_EQUAL_UINT8(command, ack.u.command_result.command);
    TEST_ASSERT_EQUAL_UINT64(1u, ack.u.command_result.operation_id);
    TEST_ASSERT_EQUAL_UINT8(IRR_COMMAND_RESULT_APPLIED, ack.u.command_result.result);
}

static void test_open_then_status_open(void)
{
    master_send(IRR_MSG_OPEN, VC_ADDR);
    drive(valve_open_done, 500);
    assert_command_result(IRR_MSG_OPEN);

    master_send(IRR_MSG_STATUS, VC_ADDR);
    expected_type = IRR_MSG_STATUS_ACK;
    drive(got_expected, 500);
    TEST_ASSERT_TRUE(got.u.status_ack.open);
    TEST_ASSERT_EQUAL_UINT32(2u, node.tx_frames);
    TEST_ASSERT_EQUAL_UINT32(0u, node.parser.errors);
    TEST_ASSERT_EQUAL_UINT32(0u, bus.collision_count);
}

static void test_close_then_status_closed(void)
{
    master_send(IRR_MSG_OPEN, VC_ADDR);
    drive(valve_open_done, 500);
    assert_command_result(IRR_MSG_OPEN);

    master_send(IRR_MSG_CLOSE, VC_ADDR);
    drive(valve_closed_done, 500);
    assert_command_result(IRR_MSG_CLOSE);

    master_send(IRR_MSG_STATUS, VC_ADDR);
    expected_type = IRR_MSG_STATUS_ACK;
    drive(got_expected, 500);
    TEST_ASSERT_FALSE(got.u.status_ack.open);
    TEST_ASSERT_EQUAL_UINT32(3u, node.tx_frames);
    TEST_ASSERT_EQUAL_UINT32(0u, node.parser.errors);
    TEST_ASSERT_EQUAL_UINT32(0u, bus.collision_count);
}

static void test_foreign_address_ignored(void)
{
    /* A unicast OPEN to another address must not move this node's valve. */
    master_send(IRR_MSG_OPEN, (uint8_t)2u);
    run_steps(100);
    TEST_ASSERT_EQUAL(IRR_VC_STATE_IDLE, vc.state);
    TEST_ASSERT_FALSE(vc_out.valve_open);
}

typedef struct {
    uint8_t rx[IRR_LINK_FRAME_MAX];
    size_t rxlen;
    size_t rxpos;
    size_t available_calls;
    size_t read_calls;
    bool continuous;
    bool zero_read;
    bool bad_read;
    bool idle;
    size_t tx_limit;
    bool bad_tx;
    size_t tx_calls;
    uint8_t sent[IRR_LINK_FRAME_MAX * 2u];
    size_t sent_len;
    size_t applied;
    size_t applied_from;
    uint8_t source;
    uint16_t session;
    irr_time_us applied_at;
    size_t rebound;
    irr_link_addr_t rebound_addr;
} fake_link_t;

static fake_link_t fake;

static size_t fake_available(void *ctx)
{
    fake_link_t *f = ctx;
    f->available_calls++;
    return f->continuous ? 1u : f->rxlen - f->rxpos;
}

static size_t fake_read(void *ctx, uint8_t *buf, size_t capacity)
{
    fake_link_t *f = ctx;
    f->read_calls++;
    TEST_ASSERT_EQUAL_UINT(1u, capacity);
    if (f->bad_read) {
        return (size_t)-1;
    }
    if (f->zero_read) {
        return 0u;
    }
    *buf = f->continuous ? 0u : f->rx[f->rxpos++];
    return 1u;
}

static bool fake_idle(void *ctx)
{
    return ((fake_link_t *)ctx)->idle;
}

static size_t fake_tx(void *ctx, const uint8_t *data, size_t len)
{
    fake_link_t *f = ctx;
    size_t count = len < f->tx_limit ? len : f->tx_limit;
    f->tx_calls++;
    if (f->bad_tx) {
        return (size_t)-1;
    }
    TEST_ASSERT_TRUE(f->sent_len + count <= sizeof(f->sent));
    memcpy(f->sent + f->sent_len, data, count);
    f->sent_len += count;
    return count;
}

static bool fake_apply(void *ctx, const irr_msg_t *in, irr_msg_t *out,
                       irr_time_us at)
{
    fake_link_t *f = ctx;
    (void)at;
    f->applied++;
    out->type = IRR_MSG_PING;
    out->u.ping.seq = in->type;
    return true;
}

static bool fake_apply_from(void *ctx, const irr_msg_t *in, irr_msg_t *out,
                            irr_time_us at, uint8_t source, uint16_t session)
{
    fake_link_t *f = ctx;
    f->applied_from++;
    f->source = source;
    f->session = session;
    f->applied_at = at;
    return fake_apply(ctx, in, out, at);
}

static void use_fake(void)
{
    memset(&fake, 0, sizeof(fake));
    fake.idle = true;
    fake.tx_limit = IRR_LINK_FRAME_MAX;
    link.ctx = &fake;
    link.rx_available = fake_available;
    link.rx_read = fake_read;
    link.idle = fake_idle;
    link.tx = fake_tx;
    irr_node_init(&node, &link, VC_ADDR, fake_apply, &fake);
}

static void fake_request_envelope(const irr_msg_t *msg, uint8_t src,
    uint8_t dst, uint16_t session, uint16_t seq)
{
    irr_link_frame_t frame;
    size_t plen;
    memset(&frame, 0, sizeof(frame));
    frame.dst = dst;
    frame.src = src;
    frame.session = session;
    frame.seq = seq;
    TEST_ASSERT_EQUAL(IRR_CODEC_OK,
        irr_msg_pack(msg, frame.payload, sizeof(frame.payload), &plen));
    frame.payload_len = (uint8_t)plen;
    TEST_ASSERT_EQUAL(IRR_LINK_OK,
        irr_link_frame_pack(&frame, fake.rx, sizeof(fake.rx), &fake.rxlen));
    fake.rxpos = 0u;
}

static void fake_request_msg(const irr_msg_t *msg, uint16_t seq)
{
    fake_request_envelope(msg, IRR_LINK_ADDR_MASTER, VC_ADDR, 17u, seq);
}

static void fake_request(irr_msg_type_t type, uint16_t seq)
{
    irr_msg_t msg;
    memset(&msg, 0, sizeof(msg));
    msg.type = type;
    fake_request_msg(&msg, seq);
}

static void receive_fake_request(void)
{
    size_t ticks = (fake.rxlen + IRR_NODE_RX_BUDGET - 1u) / IRR_NODE_RX_BUDGET;
    for (size_t i = 0u; i < ticks + IRR_NODE_IDLE_GAP; i++) {
        irr_node_tick(&node, now_us);
    }
}

static void fake_rebind(void *ctx, irr_link_addr_t addr)
{
    fake_link_t *f = ctx;
    f->rebound++;
    f->rebound_addr = addr;
}

static void test_reserved_set_address_has_no_effect_or_response(void)
{
    static const uint8_t addresses[] = {0u, 255u};
    irr_msg_t msg = {0};
    uint8_t saved[IRR_LINK_FRAME_MAX];
    msg.type = IRR_MSG_SET_ADDRESS;
    for (unsigned busy = 0u; busy < 2u; busy++) {
        use_fake();
        irr_node_set_rebind(&node, fake_rebind, &fake);
        fake.tx_limit = 0u;
        if (busy) {
            fake_request(IRR_MSG_STATUS, 1u);
            receive_fake_request();
        }
        size_t len = node.txlen;
        memcpy(saved, node.txbuf, sizeof(saved));
        for (size_t i = 0u; i < sizeof(addresses); i++) {
            msg.u.set_address.address = addresses[i];
            fake_request_msg(&msg, (uint16_t)(2u + i));
            receive_fake_request();
            TEST_ASSERT_EQUAL_UINT8(VC_ADDR, node.addr);
            TEST_ASSERT_EQUAL_UINT(0u, fake.rebound);
            TEST_ASSERT_EQUAL_UINT(busy, fake.applied);
            TEST_ASSERT_EQUAL_UINT32(i + 1u, node.rx_rejected);
            TEST_ASSERT_EQUAL_UINT(busy, node.pending);
            TEST_ASSERT_EQUAL_UINT(len, node.txlen);
            TEST_ASSERT_EQUAL_MEMORY(saved, node.txbuf, sizeof(saved));
            TEST_ASSERT_EQUAL_UINT(0u, fake.sent_len);
        }
        fake.tx_limit = IRR_LINK_FRAME_MAX;
        irr_node_tick(&node, 0);
        fake_request(IRR_MSG_STATUS, 4u);
        receive_fake_request();
        TEST_ASSERT_EQUAL_UINT(busy + 1u, fake.applied);
        TEST_ASSERT_FALSE(node.pending);
    }
}

static void test_set_address_accepts_valid_bounds(void)
{
    static const uint8_t addresses[] = {1u, 254u};
    irr_msg_t msg = {0}, ack;
    irr_link_frame_t frame;
    msg.type = IRR_MSG_SET_ADDRESS;
    for (size_t i = 0u; i < sizeof(addresses); i++) {
        use_fake();
        irr_node_set_rebind(&node, fake_rebind, &fake);
        msg.u.set_address.address = addresses[i];
        fake_request_msg(&msg, 1u);
        receive_fake_request();
        TEST_ASSERT_EQUAL_UINT8(addresses[i], node.addr);
        TEST_ASSERT_EQUAL_UINT8(addresses[i], fake.rebound_addr);
        TEST_ASSERT_EQUAL_UINT(1u, fake.rebound);
        TEST_ASSERT_EQUAL_UINT(0u, fake.applied);
        TEST_ASSERT_EQUAL_UINT32(0u, node.rx_rejected);
        TEST_ASSERT_EQUAL(IRR_LINK_OK,
            irr_link_frame_unpack(fake.sent, fake.sent_len, &frame));
        TEST_ASSERT_EQUAL_UINT8(addresses[i], frame.src);
        TEST_ASSERT_EQUAL(IRR_CODEC_OK,
            irr_msg_unpack(frame.payload, frame.payload_len, &ack));
        TEST_ASSERT_EQUAL(IRR_MSG_SET_ADDRESS_ACK, ack.type);
        TEST_ASSERT_EQUAL_UINT8(addresses[i], ack.u.set_address_ack.address);
    }
}

static void test_continuous_rx_returns_and_local_lease_expires(void)
{
    use_fake();
    fake.continuous = true;
    TEST_ASSERT_TRUE(irr_vc_command(&vc, VC_ADDR, IRR_VC_CMD_OPEN, 1000, 0));
    step_vc();
    TEST_ASSERT_TRUE(vc_out.valve_open);
    for (size_t i = 0u; i < 3u; i++) {
        fake.read_calls = 0u;
        fake.available_calls = 0u;
        irr_node_tick(&node, now_us);
        TEST_ASSERT_EQUAL_UINT(IRR_NODE_RX_BUDGET, fake.read_calls);
        TEST_ASSERT_EQUAL_UINT(IRR_NODE_RX_BUDGET, fake.available_calls);
        now_us += 1000;
        step_vc();
    }
    TEST_ASSERT_FALSE(vc_out.valve_open);
    TEST_ASSERT_EQUAL_UINT(0u, fake.applied);
}

static void test_frame_spans_rx_budgets_without_idle_gap(void)
{
    use_fake();
    fake_request(IRR_MSG_PC_START, 9u);
    TEST_ASSERT_TRUE(fake.rxlen > IRR_NODE_RX_BUDGET);
    irr_node_tick(&node, 0);
    TEST_ASSERT_EQUAL_UINT(IRR_NODE_RX_BUDGET, node.parser.len);
    TEST_ASSERT_EQUAL_UINT(0u, node.parser.idle);
    TEST_ASSERT_EQUAL_UINT(0u, fake.applied);
    receive_fake_request();
    TEST_ASSERT_EQUAL_UINT(1u, fake.applied);
    TEST_ASSERT_EQUAL_UINT32(1u, node.rx_frames);
    TEST_ASSERT_EQUAL_UINT32(1u, node.tx_frames);
    TEST_ASSERT_EQUAL_UINT32(0u, node.parser.errors);
}

static void test_partial_and_zero_tx_retry_exact_suffix(void)
{
    uint8_t expected[IRR_LINK_FRAME_MAX];
    size_t expected_len;
    use_fake();
    fake.tx_limit = 0u;
    fake_request(IRR_MSG_STATUS, 23u);
    receive_fake_request();
    TEST_ASSERT_TRUE(node.pending);
    TEST_ASSERT_EQUAL_UINT(1u, fake.tx_calls);
    expected_len = node.txlen;
    memcpy(expected, node.txbuf, expected_len);
    for (size_t i = 0u; i < expected_len; i++) {
        size_t before = fake.tx_calls;
        fake.tx_limit = i % 2u == 0u ? 2u : 0u;
        irr_node_tick(&node, 0);
        TEST_ASSERT_EQUAL_UINT(before + 1u, fake.tx_calls);
        TEST_ASSERT_EQUAL_UINT(fake.sent_len, node.txpos);
        if (!node.pending) {
            break;
        }
    }
    fake.tx_limit = IRR_LINK_FRAME_MAX;
    irr_node_tick(&node, 0);
    TEST_ASSERT_FALSE(node.pending);
    TEST_ASSERT_EQUAL_UINT(expected_len, fake.sent_len);
    TEST_ASSERT_EQUAL_MEMORY(expected, fake.sent, expected_len);
    TEST_ASSERT_EQUAL_UINT32(1u, node.tx_frames);
    TEST_ASSERT_EQUAL_UINT32(0u, node.tx_errors);
}

static void test_pending_response_refuses_second_request_without_overwrite(void)
{
    uint8_t expected[IRR_LINK_FRAME_MAX];
    size_t expected_len;
    irr_msg_t msg = {0};
    use_fake();
    fake.tx_limit = 0u;
    fake_request(IRR_MSG_STATUS, 31u);
    receive_fake_request();
    expected_len = node.txlen;
    memcpy(expected, node.txbuf, expected_len);
    msg.type = IRR_MSG_SET_ADDRESS;
    msg.u.set_address.address = 254u;
    fake_request_msg(&msg, 32u);
    receive_fake_request();
    TEST_ASSERT_EQUAL_UINT(1u, fake.applied);
    TEST_ASSERT_EQUAL_UINT32(1u, node.rx_rejected);
    TEST_ASSERT_EQUAL_UINT8(VC_ADDR, node.addr);
    TEST_ASSERT_EQUAL_UINT(expected_len, node.txlen);
    TEST_ASSERT_EQUAL_MEMORY(expected, node.txbuf, expected_len);
    fake.tx_limit = IRR_LINK_FRAME_MAX;
    irr_node_tick(&node, 0);
    TEST_ASSERT_EQUAL_MEMORY(expected, fake.sent, expected_len);
    fake_request(IRR_MSG_STATUS, 32u);
    receive_fake_request();
    TEST_ASSERT_EQUAL_UINT(2u, fake.applied);
    TEST_ASSERT_EQUAL_UINT32(2u, node.tx_frames);
}

static void test_zero_and_overreported_rx_do_not_feed_parser(void)
{
    use_fake();
    fake.continuous = true;
    fake.zero_read = true;
    irr_node_tick(&node, 0);
    TEST_ASSERT_EQUAL_UINT(1u, fake.read_calls);
    TEST_ASSERT_EQUAL_UINT(0u, node.parser.len);
    TEST_ASSERT_EQUAL_UINT32(0u, node.rx_errors);
    fake.zero_read = false;
    fake.bad_read = true;
    irr_node_tick(&node, 0);
    TEST_ASSERT_EQUAL_UINT(2u, fake.read_calls);
    TEST_ASSERT_EQUAL_UINT(0u, node.parser.len);
    TEST_ASSERT_EQUAL_UINT32(1u, node.rx_errors);
    TEST_ASSERT_EQUAL_UINT32(0u, node.rx_frames);
}

static void test_overreported_tx_latches_fault_without_false_completion(void)
{
    use_fake();
    fake.tx_limit = 2u;
    fake_request(IRR_MSG_STATUS, 41u);
    receive_fake_request();
    TEST_ASSERT_EQUAL_UINT(2u, node.txpos);
    fake.bad_tx = true;
    irr_node_tick(&node, 0);
    TEST_ASSERT_TRUE(node.pending);
    TEST_ASSERT_TRUE(node.tx_fault);
    TEST_ASSERT_EQUAL_UINT32(1u, node.tx_errors);
    TEST_ASSERT_EQUAL_UINT32(0u, node.tx_frames);
    TEST_ASSERT_EQUAL_UINT(2u, node.txpos);
    for (size_t i = 0u; i < 5u; i++) {
        irr_node_tick(&node, 0);
    }
    TEST_ASSERT_EQUAL_UINT(2u, fake.tx_calls);
    TEST_ASSERT_EQUAL_UINT32(1u, node.tx_errors);
    fake_request(IRR_MSG_STOP_ALL, 42u);
    receive_fake_request();
    TEST_ASSERT_EQUAL_UINT(2u, fake.applied);
    TEST_ASSERT_EQUAL_UINT32(1u, node.protective_unacknowledged);
    TEST_ASSERT_EQUAL_UINT(2u, fake.tx_calls);
    TEST_ASSERT_EQUAL_UINT(2u, node.txpos);
    TEST_ASSERT_TRUE(node.pending);
    TEST_ASSERT_TRUE(node.tx_fault);
}

static void test_busy_wire_retains_response_without_tx_call(void)
{
    use_fake();
    fake.idle = false;
    fake_request(IRR_MSG_STATUS, 51u);
    receive_fake_request();
    TEST_ASSERT_TRUE(node.pending);
    TEST_ASSERT_EQUAL_UINT(0u, fake.tx_calls);
    TEST_ASSERT_EQUAL_UINT32(0u, node.tx_frames);
    fake.idle = true;
    irr_node_tick(&node, 0);
    TEST_ASSERT_FALSE(node.pending);
    TEST_ASSERT_EQUAL_UINT(1u, fake.tx_calls);
    TEST_ASSERT_EQUAL_UINT32(1u, node.tx_frames);
}

static void test_protective_ack_discarded_and_pending_start_refused(void)
{
    static const irr_msg_type_t protective[] = {
        IRR_MSG_CLOSE, IRR_MSG_PC_STOP, IRR_MSG_STOP_ALL
    };
    uint8_t expected[IRR_LINK_FRAME_MAX];
    size_t expected_len;
    irr_link_frame_t response;
    use_fake();
    fake.tx_limit = 0u;
    fake_request(IRR_MSG_STATUS, 61u);
    receive_fake_request();
    expected_len = node.txlen;
    memcpy(expected, node.txbuf, expected_len);
    for (size_t i = 0u; i < sizeof(protective) / sizeof(protective[0]); i++) {
        fake_request(protective[i], (uint16_t)(62u + i));
        receive_fake_request();
        TEST_ASSERT_EQUAL_UINT(i + 2u, fake.applied);
        TEST_ASSERT_EQUAL_UINT32(i + 1u, node.protective_unacknowledged);
        TEST_ASSERT_EQUAL_MEMORY(expected, node.txbuf, expected_len);
        TEST_ASSERT_EQUAL_UINT(expected_len, node.txlen);
        TEST_ASSERT_EQUAL_UINT(0u, node.txpos);
        TEST_ASSERT_TRUE(node.pending);
        TEST_ASSERT_EQUAL_UINT(0u, fake.sent_len);
    }
    fake_request(IRR_MSG_PC_START, 65u);
    receive_fake_request();
    fake_request(IRR_MSG_OPEN, 66u);
    receive_fake_request();
    TEST_ASSERT_EQUAL_UINT(4u, fake.applied);
    TEST_ASSERT_EQUAL_UINT32(2u, node.rx_rejected);
    TEST_ASSERT_EQUAL_UINT32(0u, node.tx_frames);
    fake.tx_limit = IRR_LINK_FRAME_MAX;
    for (size_t i = 0u; i < 5u; i++) {
        irr_node_tick(&node, 0);
    }
    TEST_ASSERT_EQUAL_UINT(expected_len, fake.sent_len);
    TEST_ASSERT_EQUAL_MEMORY(expected, fake.sent, expected_len);
    TEST_ASSERT_EQUAL(IRR_LINK_OK,
        irr_link_frame_unpack(fake.sent, fake.sent_len, &response));
    TEST_ASSERT_EQUAL_UINT16(61u, response.seq);
    TEST_ASSERT_EQUAL_UINT32(1u, node.tx_frames);
    TEST_ASSERT_FALSE(node.pending);
}

static void test_pending_zero_tx_does_not_block_scoped_vc_close(void)
{
    uint8_t expected[IRR_LINK_FRAME_MAX];
    size_t expected_len;
    irr_msg_t msg;
    use_fake();
    irr_node_init(&node, &link, VC_ADDR, irr_vc_node_apply, &vc_ctx);
    TEST_ASSERT_EQUAL(IRR_VC_RESULT_APPLIED,
        irr_vc_open_op(&vc, VC_ADDR, 7u, 1000000u, 1000000u, 0));
    step_vc();
    TEST_ASSERT_TRUE(vc_out.valve_open);
    fake.tx_limit = 0u;
    fake_request(IRR_MSG_STATUS, 71u);
    receive_fake_request();
    expected_len = node.txlen;
    memcpy(expected, node.txbuf, expected_len);
    memset(&msg, 0, sizeof(msg));
    msg.type = IRR_MSG_CLOSE;
    msg.u.vc_close.operation_id = 6u;
    fake_request_msg(&msg, 72u);
    receive_fake_request();
    step_vc();
    TEST_ASSERT_TRUE(vc_out.valve_open);
    msg.u.vc_close.operation_id = 7u;
    fake_request_msg(&msg, 73u);
    receive_fake_request();
    step_vc();
    TEST_ASSERT_FALSE(vc_out.valve_open);
    TEST_ASSERT_EQUAL_UINT32(2u, node.protective_unacknowledged);
    TEST_ASSERT_EQUAL_UINT32(0u, node.rx_rejected);
    TEST_ASSERT_EQUAL_UINT32(0u, node.tx_frames);
    TEST_ASSERT_EQUAL_UINT(0u, fake.sent_len);
    TEST_ASSERT_EQUAL_MEMORY(expected, node.txbuf, expected_len);
    TEST_ASSERT_EQUAL_UINT(expected_len, node.txlen);
    TEST_ASSERT_EQUAL_UINT(0u, node.txpos);
    TEST_ASSERT_TRUE(node.pending);
}

static void test_pending_zero_tx_does_not_block_scoped_pc_stop(void)
{
    irr_pc_t pc;
    irr_pc_node_ctx_t ctx;
    irr_pc_order_t order;
    irr_msg_t msg;
    uint8_t expected[IRR_LINK_FRAME_MAX];
    size_t expected_len;
    use_fake();
    irr_pc_init(&pc, NULL);
    TEST_ASSERT_TRUE(irr_pc_reset(&pc, 0));
    irr_pc_node_init(&ctx, &pc, 0);
    irr_node_init(&node, &link, VC_ADDR, irr_pc_node_apply, &ctx);
    irr_node_set_apply_from(&node, irr_pc_node_apply_from);
    memset(&order, 0, sizeof(order));
    order.volume_ul = 5000u;
    order.deadline = 30000000;
    order.permit_expiry = 5000000;
    TEST_ASSERT_TRUE(irr_pc_start_op(&pc, &order, 7u, 0));
    TEST_ASSERT_EQUAL(IRR_PC_STATE_PRIMING, pc.state);
    fake.tx_limit = 0u;
    fake_request(IRR_MSG_PC_STATUS, 81u);
    receive_fake_request();
    expected_len = node.txlen;
    memcpy(expected, node.txbuf, expected_len);
    memset(&msg, 0, sizeof(msg));
    msg.type = IRR_MSG_PC_STOP;
    msg.u.pc_stop.operation_id = 6u;
    fake_request_msg(&msg, 82u);
    receive_fake_request();
    TEST_ASSERT_EQUAL(IRR_PC_STATE_PRIMING, pc.state);
    msg.u.pc_stop.operation_id = 7u;
    fake_request_msg(&msg, 83u);
    receive_fake_request();
    TEST_ASSERT_EQUAL(IRR_PC_STATE_COASTING, pc.state);
    TEST_ASSERT_EQUAL_UINT32(2u, node.protective_unacknowledged);
    TEST_ASSERT_EQUAL_UINT32(0u, node.rx_rejected);
    TEST_ASSERT_EQUAL_UINT32(0u, node.tx_frames);
    TEST_ASSERT_EQUAL_UINT(0u, fake.sent_len);
    TEST_ASSERT_EQUAL_MEMORY(expected, node.txbuf, expected_len);
    TEST_ASSERT_EQUAL_UINT(expected_len, node.txlen);
    TEST_ASSERT_EQUAL_UINT(0u, node.txpos);
    TEST_ASSERT_TRUE(node.pending);
}

static void test_pending_response_still_fences_unseen_pc_start(void)
{
    irr_pc_t pc;
    irr_pc_node_ctx_t ctx = {0};
    irr_msg_t msg = {0};
    uint8_t response[IRR_LINK_FRAME_MAX];
    use_fake();
    irr_pc_init(&pc, NULL);
    TEST_ASSERT_TRUE(irr_pc_reset(&pc, 0));
    irr_pc_node_init(&ctx, &pc, 0);
    irr_node_init(&node, &link, VC_ADDR, irr_pc_node_apply, &ctx);
    irr_node_set_apply_from(&node, irr_pc_node_apply_from);
    fake.tx_limit = 0;
    fake_request(IRR_MSG_PC_STATUS, 91);
    receive_fake_request();
    size_t len = node.txlen;
    memcpy(response, node.txbuf, len);
    msg.type = IRR_MSG_PC_STOP;
    msg.u.pc_stop.operation_id = 42;
    fake_request_msg(&msg, 92);
    receive_fake_request();
    TEST_ASSERT_EQUAL_UINT64(42, pc.last_operation_id);
    TEST_ASSERT_FALSE(pc.order_active);
    TEST_ASSERT_FALSE(pc.stop_verified);
    TEST_ASSERT_EQUAL_UINT32(1, node.protective_unacknowledged);
    TEST_ASSERT_EQUAL_MEMORY(response, node.txbuf, len);
    fake.tx_limit = IRR_LINK_FRAME_MAX;
    irr_node_tick(&node, now_us);
    TEST_ASSERT_FALSE(node.pending);
    msg.type = IRR_MSG_PC_START;
    msg.u.pc_start.operation_id = 42;
    msg.u.pc_start.volume_ul = 5000;
    msg.u.pc_start.timeout_ms = 1000;
    msg.u.pc_start.permit_ms = 1000;
    fake_request_msg(&msg, 93);
    receive_fake_request();
    TEST_ASSERT_FALSE(pc.order_active);
    TEST_ASSERT_EQUAL_INT(IRR_PC_STATE_IDLE, pc.state);
    TEST_ASSERT_FALSE(pc.dose_complete);
}

static void test_ingress_rejects_wrong_source_zero_tokens_and_response_direction(void)
{
    static const irr_msg_type_t requests[] = {
        IRR_MSG_PING, IRR_MSG_TELEMETRY, IRR_MSG_HELLO, IRR_MSG_OPEN,
        IRR_MSG_CLOSE, IRR_MSG_STATUS, IRR_MSG_PC_START, IRR_MSG_PC_STOP,
        IRR_MSG_PC_RENEW, IRR_MSG_PC_STATUS, IRR_MSG_SET_ADDRESS,
        IRR_MSG_VC_RENEW, IRR_MSG_STOP_ALL
    };
    static const irr_msg_type_t responses[] = {
        IRR_MSG_HELLO_ACK, IRR_MSG_STATUS_ACK, IRR_MSG_PC_STATUS_ACK,
        IRR_MSG_SET_ADDRESS_ACK, IRR_MSG_COMMAND_RESULT
    };
    irr_msg_t msg = {0};
    for (size_t i = 0; i < sizeof(requests) / sizeof(requests[0]); ++i) {
        msg.type = requests[i];
        for (unsigned invalid = 0; invalid < 4; ++invalid) {
            use_fake();
            fake_request_envelope(&msg,
                invalid == 0 ? 2 : invalid == 1 ? IRR_LINK_ADDR_BROADCAST : IRR_LINK_ADDR_MASTER,
                VC_ADDR, invalid == 2 ? 0 : 17, invalid == 3 ? 0 : 1);
            receive_fake_request();
            TEST_ASSERT_EQUAL_UINT(0, fake.applied);
            TEST_ASSERT_EQUAL_UINT32(1, node.rx_rejected);
            TEST_ASSERT_EQUAL_UINT32(1, node.rx_frames);
            TEST_ASSERT_FALSE(node.pending);
            TEST_ASSERT_EQUAL_UINT(0, fake.sent_len);
            TEST_ASSERT_EQUAL_UINT8(VC_ADDR, node.addr);
        }
    }
    for (size_t i = 0; i < sizeof(responses) / sizeof(responses[0]); ++i) {
        use_fake();
        msg.type = responses[i];
        if (msg.type == IRR_MSG_COMMAND_RESULT) msg.u.command_result.command = IRR_MSG_CLOSE;
        fake_request_msg(&msg, 1);
        receive_fake_request();
        TEST_ASSERT_EQUAL_UINT(0, fake.applied);
        TEST_ASSERT_EQUAL_UINT32(1, node.rx_rejected);
        TEST_ASSERT_EQUAL_UINT(0, fake.sent_len);
    }
}

static void test_broadcast_only_discovers_or_stops_without_ack_collision(void)
{
    irr_msg_t msg = {0};
    for (unsigned type = 0; type < IRR_MSG_COUNT; ++type) {
        use_fake();
        memset(&msg, 0, sizeof(msg));
        msg.type = (irr_msg_type_t)type;
        if (msg.type == IRR_MSG_COMMAND_RESULT) msg.u.command_result.command = IRR_MSG_CLOSE;
        fake_request_envelope(&msg, IRR_LINK_ADDR_MASTER,
            IRR_LINK_ADDR_BROADCAST, 17, 1);
        receive_fake_request();
        if (type == IRR_MSG_HELLO) {
            TEST_ASSERT_EQUAL_UINT(1, fake.applied);
            TEST_ASSERT_EQUAL_UINT32(1, node.tx_frames);
        } else if (type == IRR_MSG_STOP_ALL) {
            TEST_ASSERT_EQUAL_UINT(1, fake.applied);
            TEST_ASSERT_EQUAL_UINT32(1, node.protective_unacknowledged);
            TEST_ASSERT_EQUAL_UINT(0, fake.sent_len);
        } else {
            TEST_ASSERT_EQUAL_UINT(0, fake.applied);
            TEST_ASSERT_EQUAL_UINT32(1, node.rx_rejected);
            TEST_ASSERT_EQUAL_UINT(0, fake.sent_len);
        }
        TEST_ASSERT_FALSE(node.pending);
        TEST_ASSERT_EQUAL_UINT8(VC_ADDR, node.addr);
    }
}

static void test_ingress_checks_precede_protection_under_backpressure(void)
{
    static const irr_msg_type_t types[] = {IRR_MSG_CLOSE, IRR_MSG_PC_STOP, IRR_MSG_STOP_ALL};
    irr_msg_t msg = {0};
    uint8_t response[IRR_LINK_FRAME_MAX];
    for (unsigned fault = 0; fault < 2; ++fault) {
        use_fake();
        fake.tx_limit = 0;
        fake_request(IRR_MSG_STATUS, 1);
        receive_fake_request();
        node.tx_fault = fault != 0;
        size_t len = node.txlen;
        memcpy(response, node.txbuf, len);
        for (size_t i = 0; i < sizeof(types) / sizeof(types[0]); ++i) {
            msg.type = types[i];
            fake_request_envelope(&msg, 2, VC_ADDR, 17, 2);
            receive_fake_request();
            fake_request_envelope(&msg, IRR_LINK_ADDR_MASTER, VC_ADDR, 0, 3);
            receive_fake_request();
        }
        TEST_ASSERT_EQUAL_UINT(1, fake.applied);
        TEST_ASSERT_EQUAL_UINT32(0, node.protective_unacknowledged);
        TEST_ASSERT_EQUAL_UINT32(6, node.rx_rejected);
        msg.type = IRR_MSG_STOP_ALL;
        fake_request_envelope(&msg, IRR_LINK_ADDR_MASTER, IRR_LINK_ADDR_BROADCAST, 17, 4);
        receive_fake_request();
        TEST_ASSERT_EQUAL_UINT(2, fake.applied);
        TEST_ASSERT_EQUAL_UINT32(1, node.protective_unacknowledged);
        TEST_ASSERT_EQUAL_UINT32(0, node.tx_frames);
        TEST_ASSERT_EQUAL_MEMORY(response, node.txbuf, len);
        TEST_ASSERT_EQUAL_UINT(len, node.txlen);
        TEST_ASSERT_TRUE(node.pending);
        TEST_ASSERT_EQUAL_INT(fault != 0, node.tx_fault);
    }
}

static void test_metadata_hook_regular_protective_guards_and_reset(void)
{
    irr_msg_t msg = {0};
    irr_link_frame_t ack;
    uint8_t queued[IRR_LINK_FRAME_MAX];
    use_fake();
    TEST_ASSERT_NULL(node.apply_from);
    irr_node_set_apply_from(&node, fake_apply_from);
    msg.type = IRR_MSG_PC_STATUS;
    fake.tx_limit = 0;
    now_us = 123456;
    fake_request_envelope(&msg, IRR_LINK_ADDR_MASTER, VC_ADDR, 31, 1);
    receive_fake_request();
    TEST_ASSERT_EQUAL_UINT(1, fake.applied_from);
    TEST_ASSERT_EQUAL_UINT(1, fake.applied);
    TEST_ASSERT_EQUAL_UINT8(IRR_LINK_ADDR_MASTER, fake.source);
    TEST_ASSERT_EQUAL_UINT16(31, fake.session);
    TEST_ASSERT_EQUAL_INT64(now_us, fake.applied_at);
    TEST_ASSERT_TRUE(node.pending);
    const size_t len = node.txlen;
    memcpy(queued, node.txbuf, len);
    msg.type = IRR_MSG_PC_START;
    fake_request_envelope(&msg, IRR_LINK_ADDR_MASTER, VC_ADDR, 32, 2);
    receive_fake_request();
    TEST_ASSERT_EQUAL_UINT(1, fake.applied_from); /* No capacity, no callback. */
    static const irr_msg_type_t protective[] = {
        IRR_MSG_PC_STOP, IRR_MSG_STOP_ALL, IRR_MSG_CLOSE
    };
    for (unsigned i = 0; i < sizeof(protective) / sizeof(protective[0]); ++i) {
        msg.type = protective[i];
        fake_request_envelope(&msg, 2, VC_ADDR, 33, (uint16_t)(3 + i));
        receive_fake_request();
        fake_request_envelope(&msg, IRR_LINK_ADDR_MASTER, VC_ADDR, 0, (uint16_t)(3 + i));
        receive_fake_request();
        TEST_ASSERT_EQUAL_UINT(i + 1, fake.applied_from);
        fake_request_envelope(&msg, IRR_LINK_ADDR_MASTER, VC_ADDR,
                              (uint16_t)(40 + i), (uint16_t)(10 + i));
        receive_fake_request();
        TEST_ASSERT_EQUAL_UINT(i + 2, fake.applied_from);
        TEST_ASSERT_EQUAL_UINT16(40 + i, fake.session);
        TEST_ASSERT_EQUAL_UINT8(IRR_LINK_ADDR_MASTER, fake.source);
        TEST_ASSERT_EQUAL_UINT32(i + 1, node.protective_unacknowledged);
        TEST_ASSERT_EQUAL_MEMORY(queued, node.txbuf, len);
        TEST_ASSERT_EQUAL_UINT(0, fake.sent_len);
    }
    msg.type = IRR_MSG_STOP_ALL;
    node.tx_fault = true;
    fake_request_envelope(&msg, IRR_LINK_ADDR_MASTER, IRR_LINK_ADDR_BROADCAST, 55, 20);
    receive_fake_request();
    TEST_ASSERT_EQUAL_UINT(5, fake.applied_from);
    TEST_ASSERT_EQUAL_UINT16(55, fake.session);
    TEST_ASSERT_EQUAL_MEMORY(queued, node.txbuf, len);
    TEST_ASSERT_TRUE(node.tx_fault);
    node.tx_fault = false;
    fake.tx_limit = IRR_LINK_FRAME_MAX;
    irr_node_tick(&node, now_us);
    TEST_ASSERT_EQUAL(IRR_LINK_OK, irr_link_frame_unpack(fake.sent, fake.sent_len, &ack));
    TEST_ASSERT_EQUAL_UINT16(31, ack.session);
    TEST_ASSERT_EQUAL_UINT16(1, ack.seq); /* Protective calls never replace ACK. */

    fake.sent_len = 0;
    irr_node_set_apply_from(&node, NULL);
    fake_request(IRR_MSG_PC_STATUS, 30);
    receive_fake_request();
    TEST_ASSERT_EQUAL_UINT(5, fake.applied_from);
    TEST_ASSERT_EQUAL_UINT(6, fake.applied); /* Legacy callback restored. */
    irr_node_set_apply_from(&node, fake_apply_from);
    irr_node_init(&node, &link, VC_ADDR, fake_apply, &fake);
    TEST_ASSERT_NULL(node.apply_from);
    fake.sent_len = 0;
    fake_request(IRR_MSG_PC_STATUS, 31);
    receive_fake_request();
    TEST_ASSERT_EQUAL_UINT(5, fake.applied_from);
    TEST_ASSERT_EQUAL_UINT(7, fake.applied);
}

static void test_pc_protective_metadata_cached_without_ack_and_ingress_refused(void)
{
    irr_pc_t pc;
    irr_pc_node_ctx_t ctx;
    irr_msg_t msg = {0}, out;
    irr_link_frame_t ack;
    use_fake();
    irr_pc_init(&pc, NULL);
    irr_pc_node_init(&ctx, &pc, 123);
    irr_node_init(&node, &link, VC_ADDR, irr_pc_node_apply, &ctx);
    irr_node_set_apply_from(&node, irr_pc_node_apply_from);
    fake.tx_limit = 0;
    msg.type = IRR_MSG_PC_STATUS;
    fake_request_msg(&msg, 1);
    receive_fake_request();
    TEST_ASSERT_TRUE(node.pending);
    uint8_t queued[IRR_LINK_FRAME_MAX];
    const size_t len = node.txlen;
    memcpy(queued, node.txbuf, len);
    msg.type = IRR_MSG_PC_STOP;
    msg.u.pc_stop.operation_id = 42;
    irr_pc_t before = pc;
    irr_pc_node_ctx_t history = ctx;
    fake_request_envelope(&msg, 2, VC_ADDR, 77, 2);
    receive_fake_request();
    TEST_ASSERT_EQUAL_UINT32(1, node.rx_rejected);
    TEST_ASSERT_EQUAL_MEMORY(&before, &pc, sizeof(pc));
    TEST_ASSERT_EQUAL_MEMORY(&history, &ctx, sizeof(ctx));
    TEST_ASSERT_EQUAL_UINT32(0, node.protective_unacknowledged);

    fake_request_envelope(&msg, IRR_LINK_ADDR_MASTER, VC_ADDR, 77, 3);
    receive_fake_request();
    TEST_ASSERT_EQUAL_UINT64(42, pc.last_operation_id);
    TEST_ASSERT_EQUAL_UINT8(1, ctx.replay_count);
    TEST_ASSERT_EQUAL_UINT8(IRR_LINK_ADDR_MASTER, ctx.replay[0].source);
    TEST_ASSERT_EQUAL_UINT16(77, ctx.replay[0].session);
    TEST_ASSERT_EQUAL_MEMORY(queued, node.txbuf, len);
    TEST_ASSERT_EQUAL_UINT32(1, node.protective_unacknowledged);
    fake.tx_limit = IRR_LINK_FRAME_MAX;
    irr_node_tick(&node, now_us);
    TEST_ASSERT_FALSE(node.pending);
    fake.sent_len = 0;
    before = pc;
    history = ctx;
    fake_request_envelope(&msg, IRR_LINK_ADDR_MASTER, VC_ADDR, 77, 4);
    receive_fake_request();
    TEST_ASSERT_EQUAL(IRR_LINK_OK, irr_link_frame_unpack(fake.sent, fake.sent_len, &ack));
    TEST_ASSERT_EQUAL_UINT16(77, ack.session);
    TEST_ASSERT_EQUAL_UINT16(4, ack.seq);
    TEST_ASSERT_EQUAL(IRR_CODEC_OK, irr_msg_unpack(ack.payload, ack.payload_len, &out));
    TEST_ASSERT_EQUAL_INT(IRR_MSG_COMMAND_RESULT, out.type);
    TEST_ASSERT_EQUAL_UINT8(IRR_MSG_PC_STOP, out.u.command_result.command);
    TEST_ASSERT_EQUAL_UINT64(42, out.u.command_result.operation_id);
    TEST_ASSERT_EQUAL_UINT8(IRR_COMMAND_RESULT_DUPLICATE, out.u.command_result.result);
    TEST_ASSERT_EQUAL_MEMORY(&before, &pc, sizeof(pc));
    TEST_ASSERT_EQUAL_MEMORY(&history, &ctx, sizeof(ctx));
    /* Even a retained identity from a wrong source cannot read/replay the ACK. */
    fake.sent_len = 0;
    fake_request_envelope(&msg, 2, VC_ADDR, 77, 5);
    receive_fake_request();
    TEST_ASSERT_EQUAL_UINT(0, fake.sent_len);
    TEST_ASSERT_EQUAL_UINT32(2, node.rx_rejected);
    TEST_ASSERT_EQUAL_MEMORY(&before, &pc, sizeof(pc));
    TEST_ASSERT_EQUAL_MEMORY(&history, &ctx, sizeof(ctx));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_metadata_hook_regular_protective_guards_and_reset);
    RUN_TEST(test_pc_protective_metadata_cached_without_ack_and_ingress_refused);
    RUN_TEST(test_hello_ack);
    RUN_TEST(test_open_then_status_open);
    RUN_TEST(test_close_then_status_closed);
    RUN_TEST(test_foreign_address_ignored);
    RUN_TEST(test_reserved_set_address_has_no_effect_or_response);
    RUN_TEST(test_set_address_accepts_valid_bounds);
    RUN_TEST(test_continuous_rx_returns_and_local_lease_expires);
    RUN_TEST(test_frame_spans_rx_budgets_without_idle_gap);
    RUN_TEST(test_partial_and_zero_tx_retry_exact_suffix);
    RUN_TEST(test_pending_response_refuses_second_request_without_overwrite);
    RUN_TEST(test_zero_and_overreported_rx_do_not_feed_parser);
    RUN_TEST(test_overreported_tx_latches_fault_without_false_completion);
    RUN_TEST(test_busy_wire_retains_response_without_tx_call);
    RUN_TEST(test_protective_ack_discarded_and_pending_start_refused);
    RUN_TEST(test_pending_zero_tx_does_not_block_scoped_vc_close);
    RUN_TEST(test_pending_zero_tx_does_not_block_scoped_pc_stop);
    RUN_TEST(test_pending_response_still_fences_unseen_pc_start);
    RUN_TEST(test_ingress_rejects_wrong_source_zero_tokens_and_response_direction);
    RUN_TEST(test_broadcast_only_discovers_or_stops_without_ack_collision);
    RUN_TEST(test_ingress_checks_precede_protection_under_backpressure);
    return UNITY_END();
}
