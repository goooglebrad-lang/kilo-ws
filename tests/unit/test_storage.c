// Requirements: FLS-T-001
#include "unity.h"

#include <string.h>

#include "shared/data/storage.h"

void setUp(void) {}
void tearDown(void) {}

static void test_put_get_roundtrip(void)
{
    irr_storage_t s;
    irr_storage_init(&s);

    const uint8_t data[] = {0x01, 0x02, 0x03, 0x04, 0x05};
    TEST_ASSERT_TRUE(irr_storage_put(&s, 0xABCD, data, 5));

    uint8_t out[IRR_STORAGE_RECORD_DATA];
    uint8_t len = 0;
    TEST_ASSERT_TRUE(irr_storage_get(&s, 0xABCD, out, &len));
    TEST_ASSERT_EQUAL_UINT8(5, len);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(data, out, 5);
}

static void test_corruption_detected(void)
{
    irr_storage_t s;
    irr_storage_init(&s);

    const uint8_t data[] = {0x10, 0x20, 0x30, 0x40};
    irr_storage_put(&s, 7, data, 4);

    /* Corrupt the stored record directly (simulates media bit flip). */
    s.records[0].data[1] ^= 0x80;

    uint8_t out[IRR_STORAGE_RECORD_DATA];
    uint8_t len = 0;
    TEST_ASSERT_FALSE(irr_storage_get(&s, 7, out, &len));
}

static void test_u32_min_serialization(void)
{
    irr_storage_t s;
    irr_storage_init(&s);

    TEST_ASSERT_TRUE(irr_storage_put_u32(&s, 0x42, 0xDEADBEEF));

    uint32_t v = 0;
    TEST_ASSERT_TRUE(irr_storage_get_u32(&s, 0x42, &v));
    TEST_ASSERT_EQUAL_UINT32(0xDEADBEEF, v);
}

static void test_full(void)
{
    irr_storage_t s;
    irr_storage_init(&s);

    for (int i = 0; i < IRR_STORAGE_MAX_RECORDS; i++) {
        TEST_ASSERT_TRUE(irr_storage_put(&s, (uint32_t)i, (const uint8_t *)"x", 1));
    }
    /* One more unique key exceeds capacity. */
    TEST_ASSERT_FALSE(irr_storage_put(&s, 9999, (const uint8_t *)"y", 1));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_put_get_roundtrip);
    RUN_TEST(test_corruption_detected);
    RUN_TEST(test_u32_min_serialization);
    RUN_TEST(test_full);
    return UNITY_END();
}
