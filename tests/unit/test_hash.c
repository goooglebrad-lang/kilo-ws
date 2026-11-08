// Requirements: SYS-T-012
#include "unity.h"

#include "shared/comm/hash.h"

void setUp(void) {}
void tearDown(void) {}

static void test_crc32_check_value(void)
{
    const uint8_t msg[9] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    TEST_ASSERT_EQUAL_UINT32(0xCBF43926u, irr_crc32(msg, sizeof(msg)));
}

static void test_streaming_equals_oneshot(void)
{
    const uint8_t data[5] = {0xDE, 0xAD, 0xBE, 0xEF, 0x42};
    uint32_t oneshot = irr_crc32(data, sizeof(data));

    irr_hash_ctx_t c;
    irr_hash_init(&c);
    irr_hash_update(&c, data, 2u);
    irr_hash_update(&c, data + 2u, 3u);
    TEST_ASSERT_EQUAL_UINT32(oneshot, irr_hash_final(&c));
}

static void test_empty_hash(void)
{
    TEST_ASSERT_EQUAL_UINT32(0u, irr_crc32(NULL, 0u));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_crc32_check_value);
    RUN_TEST(test_streaming_equals_oneshot);
    RUN_TEST(test_empty_hash);
    return UNITY_END();
}
