// Requirements: COM-T-007
#include "unity.h"

#include "shared/comm/transport.h"

void setUp(void) {}
void tearDown(void) {}

static void test_single_frame_delivery(void)
{
    irr_bus_t bus;
    irr_bus_init(&bus);
    irr_bus_add_node(&bus, 0);
    irr_bus_add_node(&bus, 1);
    irr_bus_add_node(&bus, 2);

    const uint8_t frame[5] = {10, 20, 30, 40, 50};
    TEST_ASSERT_TRUE(irr_bus_send(&bus, 0, frame, 5));

    for (int i = 0; i < 5; i++) {
        irr_bus_step(&bus);
    }

    irr_bus_node_t *n1 = irr_bus_node(&bus, 1);
    irr_bus_node_t *n2 = irr_bus_node(&bus, 2);
    TEST_ASSERT_EQUAL(IRR_BUS_RX_FRAME, n1->rx_state);
    TEST_ASSERT_EQUAL_UINT8(5, n1->rx_len);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(frame, n1->rx_buf, 5);
    TEST_ASSERT_EQUAL(IRR_BUS_RX_FRAME, n2->rx_state);
    TEST_ASSERT_EQUAL_UINT32(1, bus.delivered_frames);
}

static void test_silence(void)
{
    irr_bus_t bus;
    irr_bus_init(&bus);
    irr_bus_add_node(&bus, 0);
    for (int i = 0; i < 10; i++) {
        irr_bus_step(&bus);
    }
    TEST_ASSERT_EQUAL_UINT32(10, bus.idle_ticks);
}

static void test_collision(void)
{
    irr_bus_t bus;
    irr_bus_init(&bus);
    irr_bus_add_node(&bus, 0);
    irr_bus_add_node(&bus, 1);
    irr_bus_add_node(&bus, 2);

    const uint8_t a[2] = {1, 2};
    const uint8_t b[2] = {3, 4};
    TEST_ASSERT_TRUE(irr_bus_send(&bus, 0, a, 2));
    TEST_ASSERT_TRUE(irr_bus_send(&bus, 1, b, 2));

    irr_bus_step(&bus);

    TEST_ASSERT_EQUAL_UINT32(1, bus.collision_count);
    irr_bus_node_t *n0 = irr_bus_node(&bus, 0);
    irr_bus_node_t *n1 = irr_bus_node(&bus, 1);
    irr_bus_node_t *n2 = irr_bus_node(&bus, 2);
    TEST_ASSERT_FALSE(n0->tx_active);
    TEST_ASSERT_FALSE(n1->tx_active);
    TEST_ASSERT_EQUAL_UINT32(1, n0->tx_collisions);
    TEST_ASSERT_EQUAL_UINT32(1, n1->tx_collisions);
    TEST_ASSERT_EQUAL(IRR_BUS_RX_COLLISION, n2->rx_state);
}

static void test_corruption(void)
{
    irr_bus_t bus;
    irr_bus_init(&bus);
    irr_bus_add_node(&bus, 0);
    irr_bus_add_node(&bus, 1);

    const uint8_t frame[2] = {0x55, 0x55};
    TEST_ASSERT_TRUE(irr_bus_send(&bus, 0, frame, 2));

    irr_bus_inject_corruption(&bus);
    irr_bus_step(&bus); /* corrupt byte 0 */
    irr_bus_step(&bus); /* deliver byte 1 */

    irr_bus_node_t *n1 = irr_bus_node(&bus, 1);
    TEST_ASSERT_EQUAL(IRR_BUS_RX_CORRUPT, n1->rx_state);
    TEST_ASSERT_EQUAL_UINT32(1, bus.corrupt_count);
    TEST_ASSERT_EQUAL_UINT8(0x55 ^ 0x01, n1->rx_buf[0]);
}

static void test_truncation_resync(void)
{
    irr_bus_t bus;
    irr_bus_init(&bus);
    irr_bus_add_node(&bus, 0);
    irr_bus_add_node(&bus, 1);

    const uint8_t partial[6] = {1, 2, 3, 4, 5, 6};
    TEST_ASSERT_TRUE(irr_bus_send(&bus, 0, partial, 6));
    irr_bus_step(&bus);
    irr_bus_step(&bus);
    irr_bus_step(&bus); /* 3 bytes on the wire, then truncate */
    irr_bus_abort_tx(&bus, 0);

    /* idle gap, then a valid frame */
    irr_bus_step(&bus);
    const uint8_t valid[3] = {7, 8, 9};
    TEST_ASSERT_TRUE(irr_bus_send(&bus, 0, valid, 3));
    irr_bus_step(&bus);
    irr_bus_step(&bus);
    irr_bus_step(&bus);

    irr_bus_node_t *n1 = irr_bus_node(&bus, 1);
    TEST_ASSERT_EQUAL(IRR_BUS_RX_FRAME, n1->rx_state);
    TEST_ASSERT_EQUAL_UINT8(3, n1->rx_len);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(valid, n1->rx_buf, 3);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_single_frame_delivery);
    RUN_TEST(test_silence);
    RUN_TEST(test_collision);
    RUN_TEST(test_corruption);
    RUN_TEST(test_truncation_resync);
    return UNITY_END();
}
