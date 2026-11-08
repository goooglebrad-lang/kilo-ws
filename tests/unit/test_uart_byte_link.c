// Requirements: COM-T-004
#include "unity.h"

#include <string.h>

#include "hal/include/uart_driver.h"
#include "hal/mcu/uart_byte_link.h"
#include "shared/comm/codec.h"
#include "shared/comm/link.h"
#include "shared/comm/message.h"
#include "shared/comm/node_runtime.h"

typedef struct {
    uint8_t rx_ring[IRR_LINK_FRAME_MAX];
    size_t rx_len;
    size_t rx_pos;

    uint8_t tx_capture[IRR_LINK_FRAME_MAX];
    size_t tx_len;

    bool de_asserted;
    int de_calls;
} mock_uart_t;

static void mock_set_de(void *ctx, bool assert)
{
    mock_uart_t *m = (mock_uart_t *)ctx;
    m->de_asserted = assert;
    m->de_calls++;
}

static bool mock_tx_busy(void *ctx)
{
    (void)ctx;
    return false;
}

static void mock_tx_byte(void *ctx, uint8_t b)
{
    mock_uart_t *m = (mock_uart_t *)ctx;
    if (m->tx_len < sizeof(m->tx_capture)) {
        m->tx_capture[m->tx_len++] = b;
    }
}

static size_t mock_rx_available(void *ctx)
{
    mock_uart_t *m = (mock_uart_t *)ctx;
    return m->rx_len - m->rx_pos;
}

static uint8_t mock_rx_read(void *ctx)
{
    mock_uart_t *m = (mock_uart_t *)ctx;
    return m->rx_ring[m->rx_pos++];
}

static bool exercise_apply(void *ctx, const irr_msg_t *in, irr_msg_t *out,
                           irr_time_us now_us)
{
    (void)ctx;
    (void)now_us;
    if (in->type == IRR_MSG_HELLO) {
        out->type = IRR_MSG_HELLO_ACK;
        out->u.hello_ack.serial = 7u;
        out->u.hello_ack.role = IRR_DEV_ROLE_VC;
        return true;
    }
    return false;
}

void setUp(void) {}
void tearDown(void) {}

static void test_node_over_uart_driver(void)
{
    mock_uart_t mock;
    irr_uart_driver_t drv;
    irr_byte_link_t link;
    irr_uart_byte_link_ctx_t uctx;
    irr_node_t node;

    irr_msg_t m;
    uint8_t payload[IRR_CODEC_MAX_SIZE];
    size_t plen = 0;
    irr_link_frame_t f;
    int i;

    /* Preload a HELLO frame into the mock UART RX ring. */
    memset(&m, 0, sizeof(m));
    m.type = IRR_MSG_HELLO;
    TEST_ASSERT_EQUAL(IRR_CODEC_OK,
                      irr_msg_pack(&m, payload, sizeof(payload), &plen));

    memset(&f, 0, sizeof(f));
    f.dst = IRR_LINK_ADDR_BROADCAST;
    f.src = IRR_LINK_ADDR_MASTER;
    f.session = 1u;
    f.seq = 1u;
    memcpy(f.payload, payload, plen);
    f.payload_len = (uint8_t)plen;

    memset(&mock, 0, sizeof(mock));
    {
        size_t flen = 0;
        TEST_ASSERT_EQUAL(IRR_LINK_OK,
                          irr_link_frame_pack(&f, mock.rx_ring, sizeof(mock.rx_ring), &flen));
        mock.rx_len = flen;
    }

    drv.ctx = &mock;
    drv.set_de = mock_set_de;
    drv.tx_busy = mock_tx_busy;
    drv.tx_byte = mock_tx_byte;
    drv.rx_available = mock_rx_available;
    drv.rx_read = mock_rx_read;

    irr_uart_byte_link_init(&link, &uctx, &drv);
    irr_node_init(&node, &link, 1u, exercise_apply, NULL);

    for (i = 0; i < 64; i++) {
        irr_node_tick(&node, 0);
    }

    TEST_ASSERT_TRUE(mock.de_calls > 0);
    TEST_ASSERT_TRUE(mock.tx_len > 0);

    {
        irr_link_frame_t rf;
        irr_msg_t rm;
        TEST_ASSERT_EQUAL(IRR_LINK_OK,
                          irr_link_frame_unpack(mock.tx_capture, mock.tx_len, &rf));
        TEST_ASSERT_EQUAL(IRR_CODEC_OK, irr_msg_unpack(rf.payload, rf.payload_len, &rm));
        TEST_ASSERT_EQUAL(IRR_MSG_HELLO_ACK, rm.type);
        TEST_ASSERT_EQUAL_UINT32(7u, rm.u.hello_ack.serial);
    }
}

static void test_null_driver_is_safe(void)
{
    irr_byte_link_t link;
    irr_uart_byte_link_ctx_t uctx;
    uint8_t b = 0xFFu;

    irr_uart_byte_link_init(&link, &uctx, NULL);
    TEST_ASSERT_EQUAL_UINT(0, link.rx_available(link.ctx));
    TEST_ASSERT_EQUAL_UINT(0, link.rx_read(link.ctx, &b, 1u));
    TEST_ASSERT_EQUAL_UINT(0, link.tx(link.ctx, &b, 1u));
    TEST_ASSERT_TRUE(link.idle(link.ctx));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_node_over_uart_driver);
    RUN_TEST(test_null_driver_is_safe);
    return UNITY_END();
}
