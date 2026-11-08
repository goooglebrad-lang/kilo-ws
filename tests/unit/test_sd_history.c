// Requirements: FLS-T-011
#include "unity.h"

#include <stdio.h>
#include <string.h>

#include "controllers/wc/api/wc_api.h"
#include "hal/host/sd_file_media.h"
#include "shared/data/history.h"
#include "shared/data/media.h"

#define PATH_SD "/tmp/kilo/sd_history_test.sd"
#define SLOTS 1000u

void setUp(void) {}
void tearDown(void) {}

static uint8_t g_backing[SLOTS * IRR_HISTORY_ENTRY_SIZE];

static void media_init(irr_media_t *m)
{
    memset(g_backing, 0xFF, sizeof(g_backing));
    irr_media_init(m, IRR_MEDIA_SD, g_backing, (uint32_t)sizeof(g_backing), 1u);
}

static void test_large_ring_wrap_and_eviction(void)
{
    irr_media_t m;
    irr_history_t h;
    media_init(&m);
    irr_history_init(&h, &m, 0, SLOTS);
    TEST_ASSERT_EQUAL_UINT32(0, irr_history_recover(&h));

    const uint8_t flags = IRR_HISTORY_FLAG_TIME_VALID | IRR_HISTORY_FLAG_SAMPLE_VALID;
    for (uint32_t i = 0; i < SLOTS + 100u; i++) {
        TEST_ASSERT_EQUAL_INT(IRR_HISTORY_OK,
                              irr_history_append(&h, IRR_HISTORY_CH_TELEMETRY,
                                                 flags, 1000 + i, (int32_t)i));
    }
    TEST_ASSERT_EQUAL_UINT32(SLOTS, irr_history_count(&h));
    TEST_ASSERT_EQUAL_UINT32(100, irr_history_evicted(&h));

    irr_history_sample_t s;
    TEST_ASSERT_EQUAL_INT(IRR_HISTORY_OK, irr_history_sample(&h, 0, &s));
    TEST_ASSERT_EQUAL_UINT32(101, s.seq); /* first 100 evicted */
    TEST_ASSERT_EQUAL_INT(IRR_HISTORY_OK, irr_history_sample(&h, SLOTS - 1u, &s));
    TEST_ASSERT_EQUAL_UINT32(SLOTS + 100u, s.seq);
}

static void test_torn_write_keeps_previous(void)
{
    irr_media_t m;
    irr_history_t h;
    media_init(&m);
    irr_history_init(&h, &m, 0, 8u);
    const uint8_t flags = IRR_HISTORY_FLAG_TIME_VALID | IRR_HISTORY_FLAG_SAMPLE_VALID;
    TEST_ASSERT_EQUAL_INT(IRR_HISTORY_OK,
                          irr_history_append(&h, IRR_HISTORY_CH_WATERING, flags,
                                             1000, 10));
    TEST_ASSERT_EQUAL_UINT32(1, irr_history_count(&h));

    /* The next slot's write fails (torn): the prior sample stays valid. */
    m.fault.fail_write_off = 1u * IRR_HISTORY_ENTRY_SIZE;
    TEST_ASSERT_TRUE(irr_history_append(&h, IRR_HISTORY_CH_WATERING, flags, 2000, 20) < 0);
    TEST_ASSERT_EQUAL_UINT32(1, irr_history_count(&h));

    irr_history_sample_t s;
    TEST_ASSERT_EQUAL_INT(IRR_HISTORY_OK, irr_history_sample(&h, 0, &s));
    TEST_ASSERT_EQUAL_INT(10, s.value);
}

static void test_sd_removal_reports_gaps(void)
{
    irr_media_t m;
    irr_history_t h;
    media_init(&m);
    irr_history_init(&h, &m, 0, 8u);
    const uint8_t flags = IRR_HISTORY_FLAG_TIME_VALID | IRR_HISTORY_FLAG_SAMPLE_VALID;
    for (int i = 0; i < 4; i++) {
        (void)irr_history_append(&h, IRR_HISTORY_CH_TELEMETRY, flags, 1000 + i, i);
    }
    /* An unreadable slot is a visible gap, not fabricated data. */
    m.fault.fail_read_off = 0u;
    (void)irr_history_recover(&h);
    TEST_ASSERT_EQUAL_UINT32(3, irr_history_count(&h));
    TEST_ASSERT_TRUE(irr_history_gaps(&h) >= 1u);
}

static void test_sd_file_roundtrip(void)
{
    (void)remove(PATH_SD);
    irr_media_t m;
    irr_history_t h;
    media_init(&m);
    irr_history_init(&h, &m, 0, 8u);
    const uint8_t flags = IRR_HISTORY_FLAG_TIME_VALID | IRR_HISTORY_FLAG_SAMPLE_VALID;
    for (int i = 0; i < 6; i++) {
        (void)irr_history_append(&h, IRR_HISTORY_CH_TELEMETRY, flags, 1000 + i, i);
    }

    irr_sd_file_media_t fm;
    irr_sd_file_media_init(&fm, &m, PATH_SD);
    TEST_ASSERT_EQUAL_INT(0, irr_sd_file_media_save(&fm));

    irr_media_t m2;
    irr_history_t h2;
    media_init(&m2); /* erased */
    irr_history_init(&h2, &m2, 0, 8u);
    irr_sd_file_media_init(&fm, &m2, PATH_SD);
    TEST_ASSERT_EQUAL_INT(0, irr_sd_file_media_load(&fm));
    TEST_ASSERT_EQUAL_UINT32(6, irr_history_recover(&h2));
    irr_history_sample_t s;
    TEST_ASSERT_EQUAL_INT(IRR_HISTORY_OK, irr_history_sample(&h2, 0, &s));
    TEST_ASSERT_EQUAL_INT(0, s.value);

    (void)remove(PATH_SD);
}

static void test_retention_budget(void)
{
    /* 100 days at one sample/minute fits the configured long-term ring. */
    const uint32_t samples_per_day = 1440u;
    TEST_ASSERT_TRUE(IRR_WC_API_SD_HISTORY_SLOTS >= samples_per_day * 100u);
    TEST_ASSERT_TRUE((uint64_t)IRR_WC_API_SD_HISTORY_SLOTS * IRR_HISTORY_ENTRY_SIZE >=
                     (uint64_t)samples_per_day * 100u * IRR_HISTORY_ENTRY_SIZE);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_large_ring_wrap_and_eviction);
    RUN_TEST(test_torn_write_keeps_previous);
    RUN_TEST(test_sd_removal_reports_gaps);
    RUN_TEST(test_sd_file_roundtrip);
    RUN_TEST(test_retention_budget);
    return UNITY_END();
}
