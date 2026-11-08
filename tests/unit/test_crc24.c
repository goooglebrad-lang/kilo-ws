// Requirements: COM-T-005
#include "unity.h"
#include "shared/comm/crc24.h"

void setUp(void) {}
void tearDown(void) {}

static void test_crc24_known_vector(void)
{
    /* CRC-24/OpenPGP canonical check value. */
    const uint8_t data[] = "123456789";
    TEST_ASSERT_EQUAL_UINT32(0x21CF02, irr_crc24(data, 9));
}

static void test_crc24_detects_single_bit_error(void)
{
    uint8_t data[] = {0x00, 0x11, 0x22, 0x33, 0x44};
    uint32_t good = irr_crc24(data, sizeof(data));
    data[2] ^= 0x01;
    TEST_ASSERT_NOT_EQUAL(good, irr_crc24(data, sizeof(data)));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_crc24_known_vector);
    RUN_TEST(test_crc24_detects_single_bit_error);
    return UNITY_END();
}
