#include "unity.h"

#include <string.h>

#include "shared/comm/host_adapter.h"
#include "shared/comm/transport.h"

void setUp(void) {}
void tearDown(void) {}

static void build_ping_frame(irr_link_frame_t *f, uint8_t dst, uint8_t src)
{
    irr_msg_t msg;
    msg.type = IRR_MSG_PING;
    msg.u.ping.seq = 99u;
    f->dst = dst;
    f->src = src;
    f->session = 1;
    f->seq = 1;
    size_t plen = 0;
    irr_msg_pack(&msg, f->payload, sizeof(f->payload), &plen);
    f->payload_len = (uint8_t)plen;
}

static void test_host_adapter_roundtrip(void)
{
    irr_bus_t bus;
    irr_bus_init(&bus);
    irr_bus_add_node(&bus, 0);
    irr_bus_add_node(&bus, 1);

    irr_virtual_adapter_ctx_t ctx;
    irr_host_adapter_t adapter;
    irr_virtual_adapter_init(&adapter, &ctx, &bus, 0);

    TEST_ASSERT_EQUAL_INT(IRR_HOST_ADAPTER_OK, adapter.open(&ctx));

    /* Host -> VC */
    irr_link_frame_t req;
    build_ping_frame(&req, 1, 0);
    uint8_t tx[IRR_LINK_FRAME_MAX];
    size_t tx_len = 0;
    irr_link_frame_pack(&req, tx, sizeof(tx), &tx_len);
    TEST_ASSERT_EQUAL_INT(IRR_HOST_ADAPTER_OK, adapter.write_frame(&ctx, tx, tx_len));

    irr_bus_node_t *vc = irr_bus_node(&bus, 1);
    for (int i = 0; i < 100 && vc->rx_state != IRR_BUS_RX_FRAME; i++) {
        irr_bus_step(&bus);
    }
    TEST_ASSERT_EQUAL(IRR_BUS_RX_FRAME, vc->rx_state);

    /* VC -> Host response */
    irr_link_frame_t rsp;
    build_ping_frame(&rsp, 0, 1);
    uint8_t rb[IRR_LINK_FRAME_MAX];
    size_t rb_len = 0;
    irr_link_frame_pack(&rsp, rb, sizeof(rb), &rb_len);
    TEST_ASSERT_TRUE(irr_bus_send(&bus, 1, rb, (uint8_t)rb_len));

    uint8_t rx[IRR_LINK_FRAME_MAX];
    size_t rx_len = 0;
    TEST_ASSERT_EQUAL_INT(IRR_HOST_ADAPTER_OK, adapter.read_frame(&ctx, rx, sizeof(rx), &rx_len));

    irr_link_frame_t decoded;
    TEST_ASSERT_EQUAL(IRR_LINK_OK, irr_link_frame_unpack(rx, rx_len, &decoded));
    TEST_ASSERT_EQUAL_UINT8(0, decoded.dst);
    TEST_ASSERT_EQUAL_UINT8(1, decoded.src);

    TEST_ASSERT_EQUAL_INT(IRR_HOST_ADAPTER_OK, adapter.close(&ctx));
}

static void test_host_adapter_busy(void)
{
    irr_bus_t bus;
    irr_bus_init(&bus);
    irr_bus_add_node(&bus, 0);
    irr_bus_add_node(&bus, 1);

    irr_virtual_adapter_ctx_t ctx;
    irr_host_adapter_t adapter;
    irr_virtual_adapter_init(&adapter, &ctx, &bus, 0);

    /* Node 1 is mid-transmission; the host must not key up. */
    const uint8_t data[2] = {1, 2};
    TEST_ASSERT_TRUE(irr_bus_send(&bus, 1, data, 2));
    TEST_ASSERT_EQUAL_INT(IRR_HOST_ADAPTER_ERR_BUSY, adapter.write_frame(&ctx, data, 2));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_host_adapter_roundtrip);
    RUN_TEST(test_host_adapter_busy);
    return UNITY_END();
}
