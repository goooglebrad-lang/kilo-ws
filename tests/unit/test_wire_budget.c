// Requirements: COM-T-011
#include "unity.h"

#include "shared/comm/link.h"
#include "shared/comm/wire_budget.h"

void setUp(void) {}
void tearDown(void) {}

static void test_115200_full_topology(void)
{
    irr_wire_budget_input_t in;
    in.baud = 115200;
    in.bits_per_byte = 10;
    in.vc_count = 32;
    in.frame_max_bytes = IRR_LINK_FRAME_MAX;
    in.active_frame_bytes = IRR_LINK_FRAME_MAX;

    irr_wire_budget_t out;
    irr_wire_budget_compute(&in, &out);

    /* 10 bits/byte at 115200 baud ~= 86.8 us -> integer 86 us. */
    TEST_ASSERT_EQUAL_UINT32(86, out.byte_time_us);

    /* frame_max_us = 41 bytes * 86 us = 3526 us. */
    TEST_ASSERT_EQUAL_UINT32(3526, out.frame_max_us);

    /* lease must cover discovery + full poll + active window. */
    TEST_ASSERT_TRUE(out.lease_us > out.poll_cycle_us);
    TEST_ASSERT_TRUE(out.lease_us > out.discovery_scan_us);
    TEST_ASSERT_TRUE(out.utilization_permille > 0);
    TEST_ASSERT_TRUE(out.utilization_permille <= 1000);
}

static void test_zero_baud_clamped(void)
{
    irr_wire_budget_input_t in;
    in.baud = 0;
    in.bits_per_byte = 10;
    in.vc_count = 1;
    in.frame_max_bytes = 41;
    in.active_frame_bytes = 41;

    irr_wire_budget_t out;
    irr_wire_budget_compute(&in, &out);
    TEST_ASSERT_TRUE(out.byte_time_us >= 1);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_115200_full_topology);
    RUN_TEST(test_zero_baud_clamped);
    return UNITY_END();
}
