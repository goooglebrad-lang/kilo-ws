#include "unity.h"

#include "shared/data/media.h"

void setUp(void) {}
void tearDown(void) {}

static void test_nor_program_and_erase(void)
{
    uint8_t backing[32];
    irr_media_t m;
    irr_media_init(&m, IRR_MEDIA_NOR, backing, sizeof(backing), 16);

    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_erase(&m, 0, 16));
    TEST_ASSERT_EQUAL_UINT8(0xFF, backing[0]);

    const uint8_t prog[2] = {0x00, 0x0F};
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_write(&m, 0, prog, 2));
    TEST_ASSERT_EQUAL_UINT8(0x00, backing[0]);
    TEST_ASSERT_EQUAL_UINT8(0x0F, backing[1]);

    /* Setting a 0 back to 1 requires erase. */
    const uint8_t bad[2] = {0xFF, 0xFF};
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_PROGRAM, irr_media_write(&m, 0, bad, 2));
}

static void test_fram_byte_write(void)
{
    uint8_t backing[8];
    irr_media_t m;
    irr_media_init(&m, IRR_MEDIA_FRAM, backing, sizeof(backing), 1);

    const uint8_t data[3] = {0xAA, 0x55, 0x01};
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_write(&m, 2, data, 3));
    TEST_ASSERT_EQUAL_UINT8(0xAA, backing[2]);
    TEST_ASSERT_EQUAL_UINT8(0x01, backing[4]);

    /* FRAM is idempotent: overwrite any value. */
    const uint8_t over = 0x00;
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_write(&m, 2, &over, 1));
    TEST_ASSERT_EQUAL_UINT8(0x00, backing[2]);
}

static void test_sd_alignment(void)
{
    uint8_t backing[512];
    irr_media_t m;
    irr_media_init(&m, IRR_MEDIA_SD, backing, sizeof(backing), 512);

    const uint8_t data[2] = {1, 2};
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ALIGN, irr_media_write(&m, 1, data, 2));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ALIGN, irr_media_write(&m, 0, data, 2));

    uint8_t block[512];
    for (int i = 0; i < 512; i++) {
        block[i] = (uint8_t)i;
    }
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_write(&m, 0, block, 512));
}

static void test_bounds(void)
{
    uint8_t backing[4];
    irr_media_t m;
    irr_media_init(&m, IRR_MEDIA_FRAM, backing, sizeof(backing), 1);

    uint8_t buf[4];
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_BOUNDS, irr_media_read(&m, 2, buf, 4));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_BOUNDS, irr_media_write(&m, 3, buf, 2));
}

static void test_fault_injection(void)
{
    uint8_t backing[16];
    irr_media_t m;
    irr_media_init(&m, IRR_MEDIA_FRAM, backing, sizeof(backing), 1);

    m.fault.fail_write_off = 4;
    const uint8_t data[8] = {0};
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_FAULT, irr_media_write(&m, 0, data, 8));
    TEST_ASSERT_EQUAL_UINT32(1, m.fault.faults);
    TEST_ASSERT_EQUAL_UINT32(IRR_FAULT_NONE, m.fault.fail_write_off);

    /* Single-shot: a second write succeeds. */
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_write(&m, 0, data, 8));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_nor_program_and_erase);
    RUN_TEST(test_fram_byte_write);
    RUN_TEST(test_sd_alignment);
    RUN_TEST(test_bounds);
    RUN_TEST(test_fault_injection);
    return UNITY_END();
}
