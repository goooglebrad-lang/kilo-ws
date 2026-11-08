// Requirements: FLS-T-002
#include "unity.h"

#include <string.h>

#include "shared/data/append_log.h"

void setUp(void) {}
void tearDown(void) {}

#define SLOT_COUNT 8u
#define BACKING_SIZE (SLOT_COUNT * IRR_LOG_ENTRY_SIZE)

static void init_log(uint8_t *backing, irr_media_t *media, irr_append_log_t *log)
{
    memset(backing, 0xFF, BACKING_SIZE);
    irr_media_init(media, IRR_MEDIA_FRAM, backing, BACKING_SIZE, 1);
    irr_append_log_init(log, media, 0, SLOT_COUNT);
}

static void test_append_recover_roundtrip(void)
{
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_append_log_t log;
    init_log(backing, &media, &log);

    const uint8_t d0[3] = {1, 2, 3};
    const uint8_t d1[2] = {4, 5};
    const uint8_t d2[1] = {6};
    TEST_ASSERT_EQUAL_INT(0, irr_append_log_append(&log, 0xAA, d0, 3));
    TEST_ASSERT_EQUAL_INT(0, irr_append_log_append(&log, 0xBB, d1, 2));
    TEST_ASSERT_EQUAL_INT(0, irr_append_log_append(&log, 0xCC, d2, 1));

    /* Fresh log over the same medium. */
    irr_append_log_t log2;
    irr_append_log_init(&log2, &media, 0, SLOT_COUNT);
    TEST_ASSERT_EQUAL_UINT32(3, irr_append_log_recover(&log2));

    irr_log_entry_t e;
    TEST_ASSERT_EQUAL_INT(0, irr_append_log_read(&log2, 0, &e));
    TEST_ASSERT_EQUAL_UINT32(1, e.id);
    TEST_ASSERT_EQUAL_UINT8(0xAA, e.kind);
    TEST_ASSERT_EQUAL_UINT8(3, e.len);

    TEST_ASSERT_EQUAL_INT(0, irr_append_log_read(&log2, 2, &e));
    TEST_ASSERT_EQUAL_UINT32(3, e.id);
    TEST_ASSERT_EQUAL_UINT8(0xCC, e.kind);
    TEST_ASSERT_EQUAL_UINT8(1, e.len);
    TEST_ASSERT_EQUAL_UINT8(6, e.data[0]);
}

static void test_torn_tail_discarded(void)
{
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_append_log_t log;
    init_log(backing, &media, &log);

    const uint8_t d[4] = {1, 2, 3, 4};
    TEST_ASSERT_EQUAL_INT(0, irr_append_log_append(&log, 1, d, 4));
    TEST_ASSERT_EQUAL_INT(0, irr_append_log_append(&log, 1, d, 4));
    TEST_ASSERT_EQUAL_INT(0, irr_append_log_append(&log, 1, d, 4));

    /* Torn 4th entry. */
    media.fault.tear_write_after = 6;
    TEST_ASSERT_EQUAL_INT(-1, irr_append_log_append(&log, 1, d, 4));

    irr_append_log_t log2;
    irr_append_log_init(&log2, &media, 0, SLOT_COUNT);
    TEST_ASSERT_EQUAL_UINT32(3, irr_append_log_recover(&log2));
    TEST_ASSERT_EQUAL_UINT32(3, log2.count);
}

static void test_full(void)
{
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_append_log_t log;
    init_log(backing, &media, &log);

    const uint8_t d[1] = {0};
    for (uint32_t i = 0; i < SLOT_COUNT; i++) {
        TEST_ASSERT_EQUAL_INT(0, irr_append_log_append(&log, 1, d, 1));
    }
    TEST_ASSERT_EQUAL_INT(-1, irr_append_log_append(&log, 1, d, 1));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_append_recover_roundtrip);
    RUN_TEST(test_torn_tail_discarded);
    RUN_TEST(test_full);
    return UNITY_END();
}
