// Requirements: COM-T-008
#include "unity.h"

#include <string.h>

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
    return vc_out.valve_open && vc.state == IRR_VC_STATE_OPEN;
}

static bool valve_closed_done(void)
{
    return !vc_out.valve_open && vc.state == IRR_VC_STATE_IDLE;
}

static void test_hello_ack(void)
{
    master_send(IRR_MSG_HELLO, IRR_LINK_ADDR_BROADCAST);
    expected_type = IRR_MSG_HELLO_ACK;
    drive(got_expected, 500);

    TEST_ASSERT_EQUAL_UINT32(0x00000001u, got.u.hello_ack.serial);
    TEST_ASSERT_EQUAL_UINT8(IRR_DEV_ROLE_VC, got.u.hello_ack.role);
}

static void test_open_then_status_open(void)
{
    master_send(IRR_MSG_OPEN, VC_ADDR);
    drive(valve_open_done, 500);

    master_send(IRR_MSG_STATUS, VC_ADDR);
    expected_type = IRR_MSG_STATUS_ACK;
    drive(got_expected, 500);
    TEST_ASSERT_TRUE(got.u.status_ack.open);
}

static void test_close_then_status_closed(void)
{
    master_send(IRR_MSG_OPEN, VC_ADDR);
    drive(valve_open_done, 500);

    master_send(IRR_MSG_CLOSE, VC_ADDR);
    drive(valve_closed_done, 500);

    master_send(IRR_MSG_STATUS, VC_ADDR);
    expected_type = IRR_MSG_STATUS_ACK;
    drive(got_expected, 500);
    TEST_ASSERT_FALSE(got.u.status_ack.open);
}

static void test_foreign_address_ignored(void)
{
    /* A unicast OPEN to another address must not move this node's valve. */
    master_send(IRR_MSG_OPEN, (uint8_t)2u);
    run_steps(100);
    TEST_ASSERT_EQUAL(IRR_VC_STATE_IDLE, vc.state);
    TEST_ASSERT_FALSE(vc_out.valve_open);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_hello_ack);
    RUN_TEST(test_open_then_status_open);
    RUN_TEST(test_close_then_status_closed);
    RUN_TEST(test_foreign_address_ignored);
    return UNITY_END();
}
