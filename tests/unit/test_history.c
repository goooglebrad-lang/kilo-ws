// Requirements: FLS-T-006
#include "unity.h"

#include <string.h>

#include "shared/data/history.h"
#include "shared/data/query.h"

void setUp(void) {}
void tearDown(void) {}

#define CAP 4u
#define BACKING_SIZE (CAP * IRR_HISTORY_ENTRY_SIZE)

#define VALID_FLAGS (uint8_t)(IRR_HISTORY_FLAG_TIME_VALID | IRR_HISTORY_FLAG_SAMPLE_VALID)

static void init_history(uint8_t *backing, irr_media_t *media, irr_history_t *h)
{
    memset(backing, 0xFF, BACKING_SIZE);
    irr_media_init(media, IRR_MEDIA_FRAM, backing, BACKING_SIZE, 1u);
    irr_history_init(h, media, 0, CAP);
}

static void test_append_and_access(void)
{
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_history_t h;
    init_history(backing, &media, &h);

    TEST_ASSERT_EQUAL_INT(IRR_HISTORY_OK,
                          irr_history_append(&h, IRR_HISTORY_CH_TELEMETRY, VALID_FLAGS, 100, 10));
    TEST_ASSERT_EQUAL_INT(IRR_HISTORY_OK,
                          irr_history_append(&h, IRR_HISTORY_CH_TELEMETRY, VALID_FLAGS, 101, 20));
    TEST_ASSERT_EQUAL_INT(IRR_HISTORY_OK,
                          irr_history_append(&h, IRR_HISTORY_CH_EVENT, VALID_FLAGS, 102, 30));

    TEST_ASSERT_EQUAL_UINT32(3, irr_history_count(&h));
    TEST_ASSERT_EQUAL_UINT32(CAP, irr_history_capacity(&h));

    irr_history_sample_t s;
    TEST_ASSERT_EQUAL_INT(IRR_HISTORY_OK, irr_history_sample(&h, 0, &s));
    TEST_ASSERT_EQUAL_UINT32(1, s.seq);
    TEST_ASSERT_EQUAL_INT32(10, s.value);
    TEST_ASSERT_EQUAL_INT(IRR_HISTORY_OK, irr_history_sample(&h, 2, &s));
    TEST_ASSERT_EQUAL_UINT8(IRR_HISTORY_CH_EVENT, s.channel);
}

static void test_ring_wrap_eviction(void)
{
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_history_t h;
    init_history(backing, &media, &h);

    /* Fill 1..4, then wrap with 5..6, evicting 1..2. */
    for (int64_t t = 0; t < 6; t++) {
        TEST_ASSERT_EQUAL_INT(IRR_HISTORY_OK,
                              irr_history_append(&h, IRR_HISTORY_CH_TELEMETRY, VALID_FLAGS,
                                                 t, (int32_t)t));
    }

    TEST_ASSERT_EQUAL_UINT32(CAP, irr_history_count(&h));
    TEST_ASSERT_EQUAL_UINT32(2, irr_history_evicted(&h));

    irr_history_sample_t s;
    TEST_ASSERT_EQUAL_INT(IRR_HISTORY_OK, irr_history_sample(&h, 0, &s));
    TEST_ASSERT_EQUAL_UINT32(3, s.seq); /* oldest retained */
    TEST_ASSERT_EQUAL_INT(IRR_HISTORY_OK, irr_history_sample(&h, 3, &s));
    TEST_ASSERT_EQUAL_UINT32(6, s.seq); /* newest */
}

static void test_reboot_recovery(void)
{
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_history_t h;
    init_history(backing, &media, &h);

    for (int64_t t = 0; t < 3; t++) {
        irr_history_append(&h, IRR_HISTORY_CH_TELEMETRY, VALID_FLAGS, t, (int32_t)t);
    }

    irr_history_t h2;
    irr_history_init(&h2, &media, 0, CAP);
    TEST_ASSERT_EQUAL_UINT32(3, irr_history_recover(&h2));
    TEST_ASSERT_EQUAL_UINT32(3, irr_history_count(&h2));

    irr_history_sample_t s;
    TEST_ASSERT_EQUAL_INT(IRR_HISTORY_OK, irr_history_sample(&h2, 2, &s));
    TEST_ASSERT_EQUAL_UINT32(3, s.seq);
    TEST_ASSERT_EQUAL_INT32(2, s.value);
}

static void test_torn_write_is_a_gap(void)
{
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_history_t h;
    init_history(backing, &media, &h);

    TEST_ASSERT_EQUAL_INT(IRR_HISTORY_OK,
                          irr_history_append(&h, IRR_HISTORY_CH_TELEMETRY, VALID_FLAGS, 100, 10));
    TEST_ASSERT_EQUAL_INT(IRR_HISTORY_OK,
                          irr_history_append(&h, IRR_HISTORY_CH_TELEMETRY, VALID_FLAGS, 101, 20));

    /* Tear the third append, leaving a corrupted slot. */
    media.fault.tear_write_after = 10;
    TEST_ASSERT_EQUAL_INT(IRR_HISTORY_ERR_MEDIA,
                          irr_history_append(&h, IRR_HISTORY_CH_TELEMETRY, VALID_FLAGS, 102, 30));
    TEST_ASSERT_EQUAL_UINT32(1, irr_history_gaps(&h));

    /* Recovery sees the corrupted slot as a visible gap. */
    irr_history_t h2;
    irr_history_init(&h2, &media, 0, CAP);
    TEST_ASSERT_EQUAL_UINT32(2, irr_history_recover(&h2));
    TEST_ASSERT_EQUAL_UINT32(1, irr_history_gaps(&h2));
}

static void test_unreadable_medium_is_a_gap(void)
{
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_history_t h;
    init_history(backing, &media, &h);

    irr_history_append(&h, IRR_HISTORY_CH_TELEMETRY, VALID_FLAGS, 100, 10);
    irr_history_append(&h, IRR_HISTORY_CH_TELEMETRY, VALID_FLAGS, 101, 20);

    /* Simulate SD removal: reads over slot 0 fail. */
    media.fault.fail_read_off = 0;
    irr_history_t h2;
    irr_history_init(&h2, &media, 0, CAP);
    TEST_ASSERT_EQUAL_UINT32(1, irr_history_recover(&h2)); /* slot 1 valid */
    TEST_ASSERT_EQUAL_UINT32(1, irr_history_gaps(&h2));    /* slot 0 unreadable */
}

static void test_capacity_population_and_wrap(void)
{
    /* Fast capacity population (no real-time replay): overrun a 128-slot ring
     * with 200 appends and verify bounded retention and eviction accounting. */
    enum { N = 128u, TOTAL = 200u };
    uint8_t backing[N * IRR_HISTORY_ENTRY_SIZE];
    irr_media_t media;
    irr_history_t h;
    memset(backing, 0xFF, sizeof(backing));
    irr_media_init(&media, IRR_MEDIA_FRAM, backing, sizeof(backing), 1u);
    irr_history_init(&h, &media, 0, N);

    for (uint32_t i = 0; i < TOTAL; i++) {
        TEST_ASSERT_EQUAL_INT(IRR_HISTORY_OK,
                              irr_history_append(&h, IRR_HISTORY_CH_TELEMETRY, VALID_FLAGS,
                                                 (int64_t)i, (int32_t)i));
    }

    TEST_ASSERT_EQUAL_UINT32(N, irr_history_count(&h));
    TEST_ASSERT_EQUAL_UINT32(TOTAL - N, irr_history_evicted(&h));
    TEST_ASSERT_EQUAL_UINT32(N, irr_history_capacity(&h));

    irr_history_sample_t oldest;
    TEST_ASSERT_EQUAL_INT(IRR_HISTORY_OK, irr_history_sample(&h, 0, &oldest));
    TEST_ASSERT_EQUAL_UINT32(TOTAL - N + 1, oldest.seq);
}

static void test_watering_channel(void)
{
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_history_t h;
    init_history(backing, &media, &h);

    TEST_ASSERT_EQUAL_INT(IRR_HISTORY_OK,
                          irr_history_append(&h, IRR_HISTORY_CH_WATERING, VALID_FLAGS, 200, 1234));

    irr_history_sample_t s;
    TEST_ASSERT_EQUAL_INT(IRR_HISTORY_OK, irr_history_sample(&h, 0, &s));
    TEST_ASSERT_EQUAL_UINT8(IRR_HISTORY_CH_WATERING, s.channel);
    TEST_ASSERT_EQUAL_INT32(1234, s.value);
}

static void test_wrapped_ring_corruption_order(void)
{
    /* F18: after a wrapped ring loses a slot to corruption, recovery must keep
     * chronological order (oldest = head), not fall back to slot 0. */
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_history_t h;
    init_history(backing, &media, &h);

    /* 6 appends into a 4-slot ring: wraps, evicting seq 1..2. */
    for (int64_t t = 0; t < 6; t++) {
        TEST_ASSERT_EQUAL_INT(IRR_HISTORY_OK,
                              irr_history_append(&h, IRR_HISTORY_CH_TELEMETRY, VALID_FLAGS,
                                                 t, (int32_t)t));
    }

    /* Corrupt the physical slot holding the oldest retained sample (seq 3). */
    uint32_t oldest = irr_history_oldest_slot(&h);
    for (uint32_t i = 0; i < IRR_HISTORY_ENTRY_SIZE; i++) {
        backing[oldest * IRR_HISTORY_ENTRY_SIZE + i] = 0x00u;
    }

    irr_history_t h2;
    irr_history_init(&h2, &media, 0, CAP);
    TEST_ASSERT_EQUAL_UINT32(3, irr_history_recover(&h2)); /* 3 valid of 4 */
    TEST_ASSERT_EQUAL_UINT32(1, irr_history_gaps(&h2));

    /* Oldest slot is the wrap head (2), not 0, so iteration stays
     * chronological across the gap (F18). */
    TEST_ASSERT_EQUAL_UINT32(2, irr_history_oldest_slot(&h2));

    /* Querying from oldest yields seq 4,5,6 in order, skipping the gap. */
    irr_history_sample_t out[4];
    uint32_t next = 0;
    uint32_t n = irr_query_range(&h2, IRR_QUERY_CHANNEL_ANY, 0, 100, 0, out, 4, &next);
    TEST_ASSERT_EQUAL_UINT32(3, n);
    TEST_ASSERT_EQUAL_UINT32(4, out[0].seq);
    TEST_ASSERT_EQUAL_UINT32(5, out[1].seq);
    TEST_ASSERT_EQUAL_UINT32(6, out[2].seq);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_append_and_access);
    RUN_TEST(test_ring_wrap_eviction);
    RUN_TEST(test_reboot_recovery);
    RUN_TEST(test_torn_write_is_a_gap);
    RUN_TEST(test_unreadable_medium_is_a_gap);
    RUN_TEST(test_capacity_population_and_wrap);
    RUN_TEST(test_wrapped_ring_corruption_order);
    RUN_TEST(test_watering_channel);
    return UNITY_END();
}
