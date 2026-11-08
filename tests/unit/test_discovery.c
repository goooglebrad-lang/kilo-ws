// Requirements: COM-F-001, COM-T-007
#include "unity.h"

#include "shared/comm/discovery.h"
#include "shared/comm/link.h"

void setUp(void) {}
void tearDown(void) {}

static void test_33_unique(void)
{
    /* F34: full baseline inventory (1 PC + 32 VCs = 33 nodes) must fit. */
    irr_discovery_device_t d[IRR_DISCOVERY_MAX_DEVICES];
    for (uint8_t i = 0; i < IRR_DISCOVERY_MAX_DEVICES; i++) {
        d[i].serial = 0x80000000u + (uint32_t)i;
    }
    irr_discovery_result_t r = irr_discovery_assign(d, IRR_DISCOVERY_MAX_DEVICES);
    TEST_ASSERT_EQUAL(IRR_DISCOVERY_OK, r.status);
    TEST_ASSERT_EQUAL_UINT8(IRR_DISCOVERY_MAX_DEVICES, r.assigned);
    TEST_ASSERT_EQUAL_UINT8(0, r.duplicate_count);

    for (uint8_t i = 0; i < IRR_DISCOVERY_MAX_DEVICES; i++) {
        TEST_ASSERT_TRUE(d[i].addr >= 1 && d[i].addr <= IRR_LINK_ADDR_MAX);
        TEST_ASSERT_FALSE(d[i].duplicate);
        for (uint8_t j = (uint8_t)(i + 1); j < IRR_DISCOVERY_MAX_DEVICES; j++) {
            TEST_ASSERT_NOT_EQUAL_UINT8(d[i].addr, d[j].addr);
        }
    }
}

static void test_duplicate_serials(void)
{
    irr_discovery_device_t d[4];
    d[0].serial = 0xAAAAAAAAu;
    d[1].serial = 0xBBBBBBBBu;
    d[2].serial = 0xAAAAAAAAu; /* duplicate of d[0] */
    d[3].serial = 0xCCCCCCCCu;

    irr_discovery_result_t r = irr_discovery_assign(d, 4);
    TEST_ASSERT_EQUAL(IRR_DISCOVERY_ERR_DUPLICATE, r.status);
    TEST_ASSERT_EQUAL_UINT8(3, r.assigned);
    TEST_ASSERT_EQUAL_UINT8(1, r.duplicate_count);

    uint8_t dup = 0;
    for (uint8_t i = 0; i < 4; i++) {
        if (d[i].duplicate) {
            dup++;
            TEST_ASSERT_EQUAL_UINT8(0, d[i].addr);
        }
    }
    TEST_ASSERT_EQUAL_UINT8(1, dup);
}

static void test_too_many(void)
{
    irr_discovery_device_t d[IRR_DISCOVERY_MAX_DEVICES + 1];
    for (uint8_t i = 0; i < IRR_DISCOVERY_MAX_DEVICES + 1; i++) {
        d[i].serial = (uint32_t)i;
    }
    irr_discovery_result_t r = irr_discovery_assign(d, IRR_DISCOVERY_MAX_DEVICES + 1);
    TEST_ASSERT_EQUAL(IRR_DISCOVERY_ERR_TOO_MANY, r.status);
}

static void test_single_device(void)
{
    irr_discovery_device_t d[1];
    d[0].serial = 0x12345678u;
    irr_discovery_result_t r = irr_discovery_assign(d, 1);
    TEST_ASSERT_EQUAL(IRR_DISCOVERY_OK, r.status);
    TEST_ASSERT_EQUAL_UINT8(1, r.assigned);
    TEST_ASSERT_EQUAL_UINT8(1, d[0].addr);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_single_device);
    RUN_TEST(test_33_unique);
    RUN_TEST(test_duplicate_serials);
    RUN_TEST(test_too_many);
    return UNITY_END();
}
