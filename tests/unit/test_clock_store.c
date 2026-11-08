// Requirements: FLS-T-010
#include <string.h>

#include "unity.h"
#include "shared/data/clock_store.h"

static uint8_t bytes[512];
static irr_media_t media;
static irr_clock_store_t store;

void setUp(void)
{
    memset(bytes, 0xff, sizeof(bytes));
    irr_media_init(&media, IRR_MEDIA_FRAM, bytes, sizeof(bytes), 1);
    irr_clock_store_init(&store, &media, 16, 400);
}
void tearDown(void) {}

static void sample(irr_clock_authority_t *out)
{
    irr_clock_authority_t c;
    irr_clock_init(&c);
    TEST_ASSERT_TRUE(irr_clock_set_limits(&c, 10000, 1000));
    TEST_ASSERT_TRUE(irr_clock_set_fixed_offset(&c, -90));
    irr_calendar_t utc = {.year = 2024, .month = 2, .day = 29,
                          .hour = 12, .millis = 123, .valid = true};
    TEST_ASSERT_TRUE(irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &utc, 42, 20, 3));
    irr_clock_note_reset(&c, 17, IRR_CLOCK_RST_WATCHDOG);
    TEST_ASSERT_TRUE(irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &utc, 42, 20, 3));
    *out = c;
}

static void recover_empty(void)
{
    irr_clock_authority_t c, before;
    memset(&c, 0xa5, sizeof(c));
    before = c;
    bool has = true;
    TEST_ASSERT_TRUE(irr_clock_store_recover(&store, &c, &has));
    TEST_ASSERT_FALSE(has);
    TEST_ASSERT_EQUAL_MEMORY(&before, &c, sizeof(c));
}

static void test_roundtrip_latest(void)
{
    recover_empty();
    irr_clock_authority_t c, out;
    sample(&c);
    TEST_ASSERT_TRUE(irr_clock_store_save(&store, &c));
    TEST_ASSERT_TRUE(irr_clock_set_fixed_offset(&c, 120));
    TEST_ASSERT_TRUE(irr_clock_store_save(&store, &c));
    irr_clock_store_init(&store, &media, 16, 400);
    bool has = false;
    TEST_ASSERT_TRUE(irr_clock_store_recover(&store, &out, &has));
    TEST_ASSERT_TRUE(has);
    TEST_ASSERT_EQUAL_INT(IRR_CLOCK_SRC_UNSYNCED, out.source);
    TEST_ASSERT_FALSE(out.utc.valid);
    TEST_ASSERT_EQUAL_INT64(0, out.synced_at_us);
    TEST_ASSERT_EQUAL_INT(2024, out.utc.year);
    TEST_ASSERT_EQUAL_INT(120, out.fixed_offset_min);
    TEST_ASSERT_EQUAL_UINT64(c.generation, out.generation);
    TEST_ASSERT_EQUAL_UINT64(20, out.error_bound_us);
    TEST_ASSERT_EQUAL_UINT32(17, out.boot_id);
    TEST_ASSERT_FALSE(irr_clock_valid(&out, 42));
}

static void test_faults_and_full(void)
{
    recover_empty();
    irr_clock_authority_t c, out;
    sample(&c);
    TEST_ASSERT_TRUE(irr_clock_store_save(&store, &c));
    uint32_t record_size = store.journal.head;
    uint8_t original[sizeof(bytes)];
    memcpy(original, bytes, sizeof(bytes));
    for (uint32_t i = 0; i < record_size; ++i) {
        memcpy(bytes, original, sizeof(bytes));
        irr_fault_reset(&media.fault);
        irr_clock_store_init(&store, &media, 16, 400);
        bool has = false;
        TEST_ASSERT_TRUE(irr_clock_store_recover(&store, &out, &has));
        media.fault.tear_write_after = i;
        TEST_ASSERT_FALSE(irr_clock_store_save(&store, &c));
        irr_fault_reset(&media.fault);
        irr_clock_store_init(&store, &media, 16, 400);
        bool result = irr_clock_store_recover(&store, &out, &has);
        if (i == 0) TEST_ASSERT_TRUE(result);
        else TEST_ASSERT_FALSE(result);
    }
    memcpy(bytes, original, sizeof(bytes));
    irr_fault_reset(&media.fault);
    irr_clock_store_init(&store, &media, 16, record_size);
    bool has = false;
    TEST_ASSERT_TRUE(irr_clock_store_recover(&store, &out, &has));
    TEST_ASSERT_FALSE(irr_clock_store_save(&store, &c));
    TEST_ASSERT_EQUAL_MEMORY(original, bytes, sizeof(bytes));
    media.fault.fail_sync = true;
    TEST_ASSERT_FALSE(irr_clock_store_recover(&store, &out, &has));
    media.fault.fail_read_off = 16;
    TEST_ASSERT_FALSE(irr_clock_store_recover(&store, &out, &has));
}

static void test_malformed_and_bounds(void)
{
    recover_empty();
    irr_clock_authority_t c, out;
    sample(&c);
    TEST_ASSERT_TRUE(irr_clock_store_save(&store, &c));
    uint32_t size = store.journal.head;
    uint8_t payload[IRR_JOURNAL_MAX_PAYLOAD], len, kind;
    uint64_t seq;
    TEST_ASSERT_EQUAL_UINT32(size, irr_journal_decode(bytes + 16, size, &seq, &kind, payload, &len));
    payload[0] = 2;
    TEST_ASSERT_EQUAL_UINT32(size, irr_journal_encode(bytes + 16 + size, size, 2, kind, payload, len));
    memset(&out, 0xa5, sizeof(out));
    irr_clock_authority_t old = out;
    bool has = true;
    TEST_ASSERT_FALSE(irr_clock_store_recover(&store, &out, &has));
    TEST_ASSERT_EQUAL_MEMORY(&old, &out, sizeof(out));
    TEST_ASSERT_TRUE(has);
    TEST_ASSERT_FALSE(irr_clock_store_save(&store, &c));
    irr_clock_store_init(&store, &media, UINT32_MAX, 100);
    TEST_ASSERT_FALSE(irr_clock_store_recover(&store, &out, &has));
    TEST_ASSERT_EQUAL_MEMORY(&old, &out, sizeof(out));
}

static void test_shapes_and_order(void)
{
    recover_empty();
    irr_clock_authority_t c, out;
    sample(&c);
    TEST_ASSERT_TRUE(irr_clock_store_save(&store, &c));
    uint32_t size = store.journal.head;
    uint8_t payload[IRR_JOURNAL_MAX_PAYLOAD], len, kind;
    uint64_t seq;
    TEST_ASSERT_EQUAL_UINT32(size, irr_journal_decode(bytes + 16, size, &seq, &kind, payload, &len));
    uint8_t saved[IRR_JOURNAL_MAX_PAYLOAD];
    memcpy(saved, payload, len);
    for (unsigned variant = 0; variant < 7; ++variant) {
        memcpy(payload, saved, len);
        uint8_t rec_kind = kind, rec_len = len;
        uint64_t rec_seq = 2;
        switch (variant) {
        case 0: rec_kind = IRR_JOURNAL_KIND_OP_START; break;
        case 1: rec_len--; break;
        case 2: rec_seq = 3; break;
        case 3: payload[2] = 2; break;
        case 4: payload[7] = 30; break;
        case 5: payload[74] = 1; break;
        default: memset(payload + 66, 0, 8); break;
        }
        memset(bytes + 16 + size, 0xff, 400 - size);
        TEST_ASSERT_NOT_EQUAL(0, irr_journal_encode(bytes + 16 + size, 400 - size,
                                                    rec_seq, rec_kind, payload, rec_len));
        bool has = false;
        memset(&out, 0x5a, sizeof(out));
        irr_clock_authority_t before = out;
        TEST_ASSERT_FALSE(irr_clock_store_recover(&store, &out, &has));
        TEST_ASSERT_EQUAL_MEMORY(&before, &out, sizeof(out));
        TEST_ASSERT_FALSE(has);
    }
    memset(bytes + 16 + size, 0xff, 400 - size);
    bytes[16 + size - 1] ^= 1;
    bool has = false;
    TEST_ASSERT_FALSE(irr_clock_store_recover(&store, &out, &has));
}

static void test_save_failures(void)
{
    recover_empty();
    irr_clock_authority_t c, out;
    sample(&c);
    irr_clock_authority_t bad = c;
    bad.fixed_offset_min = 1440;
    TEST_ASSERT_FALSE(irr_clock_store_save(&store, &bad));
    bad = c; bad.generation = UINT64_MAX;
    TEST_ASSERT_FALSE(irr_clock_store_save(&store, &bad));
    bad = c; bad.utc.day = 30;
    TEST_ASSERT_FALSE(irr_clock_store_save(&store, &bad));
    media.fault.fail_sync = true;
    TEST_ASSERT_FALSE(irr_clock_store_save(&store, &c));
    TEST_ASSERT_FALSE(store.ready);
    bool has = false;
    TEST_ASSERT_TRUE(irr_clock_store_recover(&store, &out, &has));
    TEST_ASSERT_TRUE(has);
    media.fault.fail_read_off = 16 + store.journal.head;
    TEST_ASSERT_FALSE(irr_clock_store_save(&store, &c));
    TEST_ASSERT_FALSE(store.ready);
    irr_fault_reset(&media.fault);
    TEST_ASSERT_TRUE(irr_clock_store_recover(&store, &out, &has));
    TEST_ASSERT_TRUE(has);
}

static void test_unavailable_and_geometry(void)
{
    irr_clock_authority_t out, before;
    memset(&out, 0xa5, sizeof(out));
    before = out;
    bool has = true;
    irr_clock_store_init(&store, NULL, 0, 100);
    TEST_ASSERT_FALSE(irr_clock_store_recover(&store, &out, &has));
    TEST_ASSERT_TRUE(has);
    TEST_ASSERT_EQUAL_MEMORY(&before, &out, sizeof(out));
    irr_clock_store_init(&store, &media, 500, 20);
    TEST_ASSERT_FALSE(irr_clock_store_recover(&store, &out, &has));
    media.erase_size = 16;
    irr_clock_store_init(&store, &media, 16, 400);
    TEST_ASSERT_FALSE(irr_clock_store_recover(&store, &out, &has));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_roundtrip_latest);
    RUN_TEST(test_faults_and_full);
    RUN_TEST(test_malformed_and_bounds);
    RUN_TEST(test_shapes_and_order);
    RUN_TEST(test_save_failures);
    RUN_TEST(test_unavailable_and_geometry);
    return UNITY_END();
}
