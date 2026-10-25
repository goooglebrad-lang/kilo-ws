#include "unity.h"

#include <stdio.h>
#include <string.h>

#include "controllers/wc/api/wc_api.h"
#include "shared/data/config_store.h"
#include "shared/data/history.h"

#define PATH1 "/tmp/kilo/wc_persist_1.bin"
#define PATH2 "/tmp/kilo/wc_persist_2.bin"

void setUp(void) {}
void tearDown(void) {}

static void test_save_load_roundtrip(void)
{
    uint8_t a[IRR_WC_API_BACKING_SIZE];
    uint8_t b[IRR_WC_API_BACKING_SIZE];
    FILE *f;
    size_t n;

    (void)remove(PATH1);
    (void)remove(PATH2);

    irr_wc_api_init();
    irr_wc_api_append_watering(2000, 20, (uint8_t)(0x01u | 0x02u));
    irr_wc_api_append_watering(2050, 30, (uint8_t)(0x01u | 0x02u));
    TEST_ASSERT_EQUAL_INT(0, irr_wc_api_persist_save(PATH1));

    /* Simulate a restart: re-init erases the backing, then load restores it. */
    irr_wc_api_init();
    TEST_ASSERT_EQUAL_INT(0, irr_wc_api_persist_load(PATH1));
    TEST_ASSERT_EQUAL_INT(0, irr_wc_api_persist_save(PATH2));

    /* The restored backing must be byte-identical to the original save. */
    f = fopen(PATH1, "rb");
    TEST_ASSERT_NOT_NULL(f);
    n = fread(a, 1u, sizeof(a), f);
    (void)fclose(f);
    TEST_ASSERT_EQUAL_UINT(sizeof(a), (unsigned)n);

    f = fopen(PATH2, "rb");
    TEST_ASSERT_NOT_NULL(f);
    n = fread(b, 1u, sizeof(b), f);
    (void)fclose(f);
    TEST_ASSERT_EQUAL_UINT(sizeof(b), (unsigned)n);

    TEST_ASSERT_EQUAL_UINT8_ARRAY(a, b, sizeof(a));

    (void)remove(PATH1);
    (void)remove(PATH2);
}

static void test_load_missing_returns_1(void)
{
    (void)remove(PATH1);
    irr_wc_api_init();
    TEST_ASSERT_EQUAL_INT(1, irr_wc_api_persist_load(PATH1));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_save_load_roundtrip);
    RUN_TEST(test_load_missing_returns_1);
    return UNITY_END();
}
