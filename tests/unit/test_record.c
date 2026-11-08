// Requirements: FLS-T-002
#include "unity.h"

#include "shared/data/record.h"

void setUp(void) {}
void tearDown(void) {}

static void test_roundtrip(void)
{
    const uint8_t payload[5] = {1, 2, 3, 4, 5};
    uint8_t buf[IRR_RECORD_MAX_SIZE];
    size_t len = 0;
    TEST_ASSERT_EQUAL(IRR_RECORD_OK,
                      irr_record_encode(3, payload, 5, buf, sizeof(buf), &len));

    uint16_t version = 0;
    uint16_t plen = 0;
    uint8_t out[8];
    TEST_ASSERT_EQUAL(IRR_RECORD_OK,
                      irr_record_decode(buf, len, &version, out, sizeof(out), &plen));
    TEST_ASSERT_EQUAL_UINT16(3, version);
    TEST_ASSERT_EQUAL_UINT16(5, plen);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(payload, out, 5);
}

static void test_trailing_padding_ok(void)
{
    const uint8_t payload[2] = {9, 8};
    uint8_t buf[IRR_RECORD_MAX_SIZE + 8];
    size_t len = 0;
    irr_record_encode(1, payload, 2, buf, sizeof(buf), &len);
    for (size_t i = len; i < len + 8; i++) {
        buf[i] = 0xFF; /* fixed-slot padding */
    }
    uint16_t plen = 0;
    uint8_t out[4];
    TEST_ASSERT_EQUAL(IRR_RECORD_OK,
                      irr_record_decode(buf, len + 8, NULL, out, sizeof(out), &plen));
    TEST_ASSERT_EQUAL_UINT16(2, plen);
}

static void test_magic_rejected(void)
{
    uint8_t buf[16] = {0};
    uint16_t plen = 0;
    TEST_ASSERT_EQUAL(IRR_RECORD_ERR_MAGIC, irr_record_decode(buf, 16, NULL, NULL, 0, &plen));
}

static void test_crc_rejected(void)
{
    const uint8_t payload[1] = {0x42};
    uint8_t buf[IRR_RECORD_MAX_SIZE];
    size_t len = 0;
    irr_record_encode(1, payload, 1, buf, sizeof(buf), &len);
    buf[8] ^= 0x01; /* corrupt payload byte */
    TEST_ASSERT_EQUAL(IRR_RECORD_ERR_CRC, irr_record_decode(buf, len, NULL, NULL, 0, NULL));
}

static void test_length_rejected(void)
{
    /* payload longer than IRR_RECORD_MAX_PAYLOAD */
    uint8_t payload[IRR_RECORD_MAX_PAYLOAD + 1] = {0};
    uint8_t buf[IRR_RECORD_MAX_SIZE + 4];
    size_t len = 0;
    TEST_ASSERT_EQUAL(IRR_RECORD_ERR_LENGTH,
                      irr_record_encode(1, payload, sizeof(payload), buf, sizeof(buf), &len));
}

static void test_short_rejected(void)
{
    uint8_t buf[4] = {0};
    TEST_ASSERT_EQUAL(IRR_RECORD_ERR_SHORT, irr_record_decode(buf, 4, NULL, NULL, 0, NULL));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_roundtrip);
    RUN_TEST(test_trailing_padding_ok);
    RUN_TEST(test_magic_rejected);
    RUN_TEST(test_crc_rejected);
    RUN_TEST(test_length_rejected);
    RUN_TEST(test_short_rejected);
    return UNITY_END();
}
