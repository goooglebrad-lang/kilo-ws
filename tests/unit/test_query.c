// Requirements: FLS-T-007
#include "unity.h"

#include <string.h>

#include "shared/data/query.h"

void setUp(void) {}
void tearDown(void) {}

#define CAP 8u
#define BACKING_SIZE (CAP * IRR_HISTORY_ENTRY_SIZE)
#define VALID_FLAGS (uint8_t)(IRR_HISTORY_FLAG_TIME_VALID | IRR_HISTORY_FLAG_SAMPLE_VALID)

static void init_history(uint8_t *backing, irr_media_t *media, irr_history_t *h)
{
    memset(backing, 0xFF, BACKING_SIZE);
    irr_media_init(media, IRR_MEDIA_FRAM, backing, BACKING_SIZE, 1u);
    irr_history_init(h, media, 0, CAP);
}

static void test_range_cursor_continuity(void)
{
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_history_t h;
    init_history(backing, &media, &h);

    for (int64_t t = 0; t < 6; t++) {
        irr_history_append(&h, IRR_HISTORY_CH_TELEMETRY, VALID_FLAGS, 1000 + t, (int32_t)t);
    }

    irr_history_sample_t out[4];
    uint32_t next = 0;
    uint32_t n = irr_query_range(&h, IRR_QUERY_CHANNEL_ANY, 1002, 1005, 0, out, 4, &next);
    TEST_ASSERT_EQUAL_UINT32(3, n); /* epochs 1002, 1003, 1004 */
    TEST_ASSERT_EQUAL_UINT32(6, next);
    TEST_ASSERT_EQUAL_INT32(2, out[0].value);

    /* Continue from the cursor: nothing further in range. */
    uint32_t m = irr_query_range(&h, IRR_QUERY_CHANNEL_ANY, 1002, 1005, next, out, 4, &next);
    TEST_ASSERT_EQUAL_UINT32(0, m);
}

static void test_aggregate_exact_bucket_edges(void)
{
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_history_t h;
    init_history(backing, &media, &h);

    /* Buckets of 100 s: [1000,1100) and [1100,1200). */
    irr_history_append(&h, IRR_HISTORY_CH_TELEMETRY, VALID_FLAGS, 1000, 10);
    irr_history_append(&h, IRR_HISTORY_CH_TELEMETRY, VALID_FLAGS, 1050, 20);
    irr_history_append(&h, IRR_HISTORY_CH_TELEMETRY, VALID_FLAGS, 1099, 30); /* last of bucket 1 */
    irr_history_append(&h, IRR_HISTORY_CH_TELEMETRY, VALID_FLAGS, 1100, 40); /* first of bucket 2 */
    irr_history_append(&h, IRR_HISTORY_CH_TELEMETRY, VALID_FLAGS, 1199, 60);

    irr_query_bucket_t b[2];
    uint32_t uncertain = 0;
    TEST_ASSERT_EQUAL_UINT32(2, irr_query_aggregate(&h, IRR_QUERY_CHANNEL_ANY, 1000, 1200, 100,
                                                    b, 2, &uncertain));

    TEST_ASSERT_EQUAL_INT64(1000, b[0].bucket_start_epoch);
    TEST_ASSERT_TRUE(b[0].has_data);
    TEST_ASSERT_EQUAL_UINT32(3, b[0].count);
    TEST_ASSERT_EQUAL_INT32(10, b[0].min);
    TEST_ASSERT_EQUAL_INT32(30, b[0].max);
    TEST_ASSERT_EQUAL_INT32(20, irr_query_bucket_mean(&b[0])); /* (10+20+30)/3 */

    TEST_ASSERT_EQUAL_INT64(1100, b[1].bucket_start_epoch);
    TEST_ASSERT_EQUAL_UINT32(2, b[1].count);
    TEST_ASSERT_EQUAL_INT32(40, b[1].min);
    TEST_ASSERT_EQUAL_INT32(60, b[1].max);
}

static void test_invalid_sample_is_a_gap_not_averaged(void)
{
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_history_t h;
    init_history(backing, &media, &h);

    /* One valid sample plus one invalid reading (e.g. sensor out of range). */
    irr_history_append(&h, IRR_HISTORY_CH_TELEMETRY, VALID_FLAGS, 1000, 10);
    irr_history_append(&h, IRR_HISTORY_CH_TELEMETRY, IRR_HISTORY_FLAG_TIME_VALID, 1001, 9999);

    irr_query_bucket_t b[1];
    uint32_t uncertain = 0;
    TEST_ASSERT_EQUAL_UINT32(1, irr_query_aggregate(&h, IRR_QUERY_CHANNEL_ANY, 1000, 1100, 100,
                                                    b, 1, &uncertain));
    TEST_ASSERT_EQUAL_UINT32(1, b[0].count); /* only the valid sample */
    TEST_ASSERT_EQUAL_UINT32(1, b[0].gaps);  /* invalid sample visible */
    TEST_ASSERT_EQUAL_INT32(10, irr_query_bucket_mean(&b[0])); /* not polluted */
}

static void test_uncertain_time_not_bucketed(void)
{
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_history_t h;
    init_history(backing, &media, &h);

    irr_history_append(&h, IRR_HISTORY_CH_TELEMETRY, VALID_FLAGS, 1000, 10);
    /* Uncertain time: no trusted epoch. */
    irr_history_append(&h, IRR_HISTORY_CH_TELEMETRY, IRR_HISTORY_FLAG_SAMPLE_VALID, 0, 50);

    irr_query_bucket_t b[1];
    uint32_t uncertain = 0;
    TEST_ASSERT_EQUAL_UINT32(1, irr_query_aggregate(&h, IRR_QUERY_CHANNEL_ANY, 1000, 1100, 100,
                                                    b, 1, &uncertain));
    TEST_ASSERT_EQUAL_UINT32(1, uncertain); /* preserved, not fabricated into a bucket */
    TEST_ASSERT_EQUAL_UINT32(1, b[0].count);
    TEST_ASSERT_EQUAL_INT32(10, irr_query_bucket_mean(&b[0]));
}

static void test_channel_filter(void)
{
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_history_t h;
    init_history(backing, &media, &h);

    irr_history_append(&h, IRR_HISTORY_CH_TELEMETRY, VALID_FLAGS, 1000, 10);
    irr_history_append(&h, IRR_HISTORY_CH_EVENT, VALID_FLAGS, 1001, 99);

    irr_query_bucket_t b[1];
    uint32_t uncertain = 0;
    TEST_ASSERT_EQUAL_UINT32(1, irr_query_aggregate(&h, IRR_HISTORY_CH_TELEMETRY, 1000, 1100, 100,
                                                    b, 1, &uncertain));
    TEST_ASSERT_EQUAL_UINT32(1, b[0].count);
    TEST_ASSERT_EQUAL_INT32(10, b[0].min);
}

static void test_coverage_is_typed_and_never_complete(void)
{
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_history_t h;
    init_history(backing, &media, &h);

    irr_history_append(&h, IRR_HISTORY_CH_TELEMETRY, VALID_FLAGS, 1000, 10);
    irr_history_append(&h, IRR_HISTORY_CH_TELEMETRY,
                       IRR_HISTORY_FLAG_SAMPLE_VALID, 1001, 50);
    irr_history_append(&h, IRR_HISTORY_CH_TELEMETRY,
                       IRR_HISTORY_FLAG_TIME_VALID, 1002, 60);
    irr_history_append(&h, IRR_HISTORY_CH_EVENT, VALID_FLAGS, 1003, 99);

    irr_query_coverage_t c;
    irr_query_coverage_fill(&h, IRR_HISTORY_CH_TELEMETRY, &c);
    TEST_ASSERT_EQUAL_UINT32(IRR_HISTORY_CH_TELEMETRY, c.channel);
    TEST_ASSERT_EQUAL_UINT32(4, c.retained);
    TEST_ASSERT_EQUAL_UINT32(CAP, c.capacity);
    TEST_ASSERT_EQUAL_UINT32(3, c.matching);
    TEST_ASSERT_EQUAL_UINT32(4, c.readable);
    TEST_ASSERT_EQUAL_UINT32(CAP - 4u, c.empty);
    TEST_ASSERT_EQUAL_UINT32(0, c.unreadable);
    TEST_ASSERT_EQUAL_UINT32(1, c.unknown_time);
    TEST_ASSERT_EQUAL_UINT32(1, c.invalid_samples);
    TEST_ASSERT_FALSE(c.wrapped);
    TEST_ASSERT_FALSE(c.ring_exhausted);
    TEST_ASSERT_FALSE(c.complete);
}

static void test_coverage_reports_ring_exhaustion(void)
{
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_history_t h;
    init_history(backing, &media, &h);

    for (int64_t i = 0; i < (int64_t)CAP + 2; i++) {
        irr_history_append(&h, IRR_HISTORY_CH_TELEMETRY, VALID_FLAGS, 1000 + i, (int32_t)i);
    }

    irr_query_coverage_t c;
    irr_query_coverage_fill(&h, IRR_QUERY_CHANNEL_ANY, &c);
    TEST_ASSERT_TRUE(c.wrapped);
    TEST_ASSERT_TRUE(c.ring_exhausted);
    TEST_ASSERT_EQUAL_UINT32(2, c.evicted);
    TEST_ASSERT_EQUAL_UINT32(CAP, c.retained);
    TEST_ASSERT_FALSE(c.complete);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_range_cursor_continuity);
    RUN_TEST(test_aggregate_exact_bucket_edges);
    RUN_TEST(test_invalid_sample_is_a_gap_not_averaged);
    RUN_TEST(test_uncertain_time_not_bucketed);
    RUN_TEST(test_channel_filter);
    RUN_TEST(test_coverage_is_typed_and_never_complete);
    RUN_TEST(test_coverage_reports_ring_exhaustion);
    return UNITY_END();
}
