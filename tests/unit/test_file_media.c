// Requirements: FLS-T-001
#include "unity.h"

#include <stdio.h>
#include <string.h>

#include "hal/host/file_media.h"
#include "shared/data/media.h"

#define SIZE 256u
#define PATH "/tmp/kilo/file_media_test.bin"

static uint8_t backing[SIZE];
static irr_media_t media;
static irr_file_media_t fm;

void setUp(void)
{
    memset(backing, 0xFF, sizeof(backing));
    irr_media_init(&media, IRR_MEDIA_MCU_FLASH, backing, SIZE, 8u);
    irr_file_media_init(&fm, &media, PATH);
    (void)remove(PATH);
}

void tearDown(void)
{
    (void)remove(PATH);
}

static void test_save_load_roundtrip(void)
{
    const uint8_t data[8] = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88};
    uint8_t buf2[SIZE];
    irr_media_t m2;
    irr_file_media_t fm2;

    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_erase(&media, 0, 16));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK,
                          irr_media_write(&media, 0, data, sizeof(data)));
    TEST_ASSERT_EQUAL_INT(0, irr_file_media_save(&fm));

    memset(buf2, 0x00, sizeof(buf2));
    irr_media_init(&m2, IRR_MEDIA_MCU_FLASH, buf2, SIZE, 8u);
    irr_file_media_init(&fm2, &m2, PATH);
    TEST_ASSERT_EQUAL_INT(0, irr_file_media_load(&fm2));

    TEST_ASSERT_EQUAL_UINT8_ARRAY(backing, buf2, SIZE);
}

static void test_load_missing_returns_1(void)
{
    TEST_ASSERT_EQUAL_INT(1, irr_file_media_load(&fm));
}

static void test_load_truncated_returns_error(void)
{
    FILE *f = fopen(PATH, "wb");
    uint8_t tiny[10] = {0};
    TEST_ASSERT_NOT_NULL(f);
    (void)fwrite(tiny, 1u, sizeof(tiny), f);
    (void)fclose(f);

    TEST_ASSERT_EQUAL_INT(-1, irr_file_media_load(&fm));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_save_load_roundtrip);
    RUN_TEST(test_load_missing_returns_1);
    RUN_TEST(test_load_truncated_returns_error);
    return UNITY_END();
}
