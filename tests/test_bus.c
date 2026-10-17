#include "../sim/bus.h"
#include "../sim/fault.h"
#include "../shared/comm/comm.h"

#include <stdio.h>
#include <string.h>

static int failures = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { printf("FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); failures++; } \
} while (0)

static uint8_t g_rx[COMM_MAX_FRAME];
static uint32_t g_rx_len;
static int g_rx_count;

static void rx_cb(void *ctx, const uint8_t *data, uint32_t len)
{
    (void)ctx;
    memcpy(g_rx, data, len);
    g_rx_len = len;
    g_rx_count++;
}

static void test_delivery(void)
{
    rs485_bus_t b;
    bus_init(&b);
    bus_attach(&b, 0x01, rx_cb, NULL);
    bus_attach(&b, 0x02, rx_cb, NULL);
    bus_attach(&b, 0x10, rx_cb, NULL);

    uint8_t frame[] = { 0x7E, 0x10, 0x01, 0x04, 0x00, 0x00, 0x7E };
    g_rx_count = 0;
    bus_send(&b, 0x01, frame, sizeof(frame));

    /* delivered to 0x02 and 0x10, not back to source 0x01 */
    CHECK(g_rx_count == 2, "frame delivered to all nodes except source");
    CHECK(b.delivered_count == 2, "delivered counter");
    CHECK(b.tx_count == 1, "tx counter");
}

static void test_drop(void)
{
    rs485_bus_t b;
    bus_init(&b);
    bus_attach(&b, 0x02, rx_cb, NULL);

    b.drop_permille = 1000;    /* drop everything */
    uint8_t frame[] = { 0x7E, 0x02, 0x01, 0x00, 0x00, 0x7E };
    g_rx_count = 0;
    bus_send(&b, 0x01, frame, sizeof(frame));

    CHECK(g_rx_count == 0, "frame dropped when drop_permille=1000");
    CHECK(b.drop_count == 1, "drop counter incremented");
}

static void test_fault_bus(void)
{
    rs485_bus_t b;
    bus_init(&b);
    fault_init();
    fault_attach_bus(&b);
    bus_attach(&b, 0x02, rx_cb, NULL);

    uint8_t frame[] = { 0x7E, 0x02, 0x01, 0x00, 0x00, 0x7E };

    fault_set(FAULT_BUS_DROP);
    g_rx_count = 0;
    bus_send(&b, 0x01, frame, sizeof(frame));
    CHECK(g_rx_count == 0, "FAULT_BUS_DROP drops frames");

    fault_clear(FAULT_BUS_DROP);
    g_rx_count = 0;
    bus_send(&b, 0x01, frame, sizeof(frame));
    CHECK(g_rx_count == 1, "clearing fault restores delivery");
}

int main(void)
{
    test_delivery();
    test_drop();
    test_fault_bus();

    if (failures == 0)
        printf("test_bus: all passed\n");
    else
        printf("test_bus: %d failure(s)\n", failures);
    return failures ? 1 : 0;
}
