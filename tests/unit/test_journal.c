// Requirements: FLS-T-005
#include "unity.h"

#include <string.h>

#include "shared/control/journal.h"

void setUp(void) {}
void tearDown(void) {}

#define REGION 512u
static uint8_t g_backing[REGION];
static irr_media_t g_media;

static void reset_backing(void)
{
    memset(g_backing, 0xFF, sizeof(g_backing));
    irr_media_init(&g_media, IRR_MEDIA_FRAM, g_backing, sizeof(g_backing), 1u);
    irr_fault_reset(&g_media.fault);
}

static void init_journal(irr_journal_t *j)
{
    irr_journal_init(j, &g_media, 0, REGION);
    (void)irr_journal_recover(j);
}

static void test_append_and_recover(void)
{
    reset_backing();
    irr_journal_t j;
    init_journal(&j);

    uint8_t p[8] = {9u, 8u, 7u, 6u, 5u, 4u, 3u, 2u};
    TEST_ASSERT_EQUAL_UINT64(1u, irr_journal_append(&j, IRR_JOURNAL_KIND_OP_START, p, 8u));
    TEST_ASSERT_EQUAL_UINT64(2u, irr_journal_append(&j, IRR_JOURNAL_KIND_OP_COMMIT, p, 8u));

    /* Recover the same medium (no re-erase): 2 records, next id resumes at 3. */
    irr_journal_t j2;
    init_journal(&j2);
    TEST_ASSERT_EQUAL_UINT32(2u, irr_journal_recover(&j2));
    TEST_ASSERT_EQUAL_UINT64(3u, j2.next_seq);
    TEST_ASSERT_EQUAL_UINT32(2u, j2.count);
}

static void test_torn_tail_fences_further_appends(void)
{
    reset_backing();
    irr_journal_t j;
    init_journal(&j);

    uint8_t p[2] = {1u, 1u};
    TEST_ASSERT_EQUAL_UINT64(1u, irr_journal_append(&j, IRR_JOURNAL_KIND_OP_START, p, 2u));

    /* Tear the next append: a partial write must not fabricate a record. */
    g_media.fault.tear_write_after = 3;
    TEST_ASSERT_EQUAL_UINT64(0u, irr_journal_append(&j, IRR_JOURNAL_KIND_OP_COMMIT, p, 2u));
    TEST_ASSERT_FALSE(j.ready);
    TEST_ASSERT_EQUAL_INT(IRR_JOURNAL_ERR_MEDIA, j.status);

    /* Recover: only the first record is valid; the torn tail is flagged. */
    irr_journal_t j2;
    init_journal(&j2);
    TEST_ASSERT_EQUAL_UINT32(1u, irr_journal_recover(&j2));
    TEST_ASSERT_EQUAL_UINT64(2u, j2.next_seq);
    TEST_ASSERT_EQUAL_UINT32(1u, j2.torn);
    TEST_ASSERT_FALSE(j2.ready);
    TEST_ASSERT_EQUAL_INT(IRR_JOURNAL_ERR_CORRUPT, j2.status);

    /* A torn tail cannot be distinguished from damaged committed evidence.
     * Do not overwrite it or reuse its sequence merely because its CRC fails. */
    uint8_t previous[REGION];
    memcpy(previous, g_backing, sizeof(previous));
    TEST_ASSERT_EQUAL_UINT64(0u, irr_journal_append(&j2, IRR_JOURNAL_KIND_OP_COMMIT, p, 2u));
    TEST_ASSERT_EQUAL_MEMORY(previous, g_backing, sizeof(previous));
}

static void test_initialization_alone_cannot_overwrite_records(void)
{
    reset_backing();
    irr_journal_t j;
    init_journal(&j);
    const uint8_t p[] = {1};
    TEST_ASSERT_EQUAL_UINT64(1, irr_journal_append(&j, IRR_JOURNAL_KIND_OP_START, p, sizeof(p)));

    irr_journal_t unopened;
    irr_journal_init(&unopened, &g_media, 0, REGION);
    uint8_t previous[REGION];
    memcpy(previous, g_backing, sizeof(previous));
    TEST_ASSERT_EQUAL_UINT64(0, irr_journal_append(&unopened, IRR_JOURNAL_KIND_OP_START,
                                                  p, sizeof(p)));
    TEST_ASSERT_EQUAL_MEMORY(previous, g_backing, sizeof(previous));
    TEST_ASSERT_EQUAL_UINT32(1, irr_journal_recover(&unopened));
    TEST_ASSERT_EQUAL_UINT64(2, irr_journal_append(&unopened, IRR_JOURNAL_KIND_OP_START,
                                                  p, sizeof(p)));
}

static void test_full_journal_rejects(void)
{
    reset_backing();
    irr_journal_t j;
    init_journal(&j);

    uint8_t big[IRR_JOURNAL_MAX_PAYLOAD];
    memset(big, 0xAA, sizeof(big));
    uint32_t n = 0u;
    while (irr_journal_append(&j, IRR_JOURNAL_KIND_OP_START, big,
                              IRR_JOURNAL_MAX_PAYLOAD) != 0u) {
        n++;
    }
    /* 512-byte region holds 2 x 175-byte records (160 payload + framing). */
    TEST_ASSERT_EQUAL_UINT32(2u, n);
    TEST_ASSERT_EQUAL_UINT32(2u, j.count);
}

static void test_oversized_payload_rejected(void)
{
    reset_backing();
    irr_journal_t j;
    init_journal(&j);
    uint8_t big[IRR_JOURNAL_MAX_PAYLOAD + 1u];
    memset(big, 0xBB, sizeof(big));
    TEST_ASSERT_EQUAL_UINT64(0u, irr_journal_append(&j, IRR_JOURNAL_KIND_OP_START, big,
                                                    IRR_JOURNAL_MAX_PAYLOAD + 1u));
}

static void test_sync_failure_fences_and_retains_ambiguous_sequence(void)
{
    reset_backing();
    irr_journal_t j;
    init_journal(&j);
    const uint8_t p[] = {1, 2};
    g_media.fault.fail_sync = true;
    TEST_ASSERT_EQUAL_UINT64(0, irr_journal_append(&j, IRR_JOURNAL_KIND_OP_START, p, sizeof(p)));
    TEST_ASSERT_FALSE(j.ready);
    TEST_ASSERT_EQUAL_UINT32(0, j.count);
    TEST_ASSERT_EQUAL_UINT32(0, j.head);
    TEST_ASSERT_EQUAL_INT(IRR_JOURNAL_ERR_MEDIA, j.status);
    uint8_t previous[REGION];
    memcpy(previous, g_backing, sizeof(previous));
    TEST_ASSERT_EQUAL_UINT64(0, irr_journal_append(&j, IRR_JOURNAL_KIND_OP_START, p, sizeof(p)));
    TEST_ASSERT_EQUAL_MEMORY(previous, g_backing, sizeof(previous));

    /* A failed sync does not mean the bytes were lost. Recovery retains them
     * as an unacknowledged record rather than returning sequence 1 again. */
    TEST_ASSERT_EQUAL_UINT32(1, irr_journal_recover(&j));
    TEST_ASSERT_TRUE(j.ready);
    TEST_ASSERT_EQUAL_UINT64(2, j.next_seq);
    TEST_ASSERT_EQUAL_UINT64(2, irr_journal_append(&j, IRR_JOURNAL_KIND_OP_START, p, sizeof(p)));
}

static void test_readback_failure_does_not_publish_success(void)
{
    reset_backing();
    irr_journal_t j;
    init_journal(&j);
    const uint8_t p[] = {1};
    g_media.fault.fail_read_off = 0;
    TEST_ASSERT_EQUAL_UINT64(0, irr_journal_append(&j, IRR_JOURNAL_KIND_OP_START, p, sizeof(p)));
    TEST_ASSERT_FALSE(j.ready);
    TEST_ASSERT_EQUAL_UINT32(0, j.count);
    TEST_ASSERT_EQUAL_UINT32(1, irr_journal_recover(&j));
    TEST_ASSERT_TRUE(j.ready);
    TEST_ASSERT_EQUAL_UINT64(2, j.next_seq);
}

static void test_unreadable_recovery_cannot_overwrite_prefix(void)
{
    reset_backing();
    irr_journal_t j;
    init_journal(&j);
    const uint8_t p[] = {1};
    TEST_ASSERT_EQUAL_UINT64(1, irr_journal_append(&j, IRR_JOURNAL_KIND_OP_START, p, sizeof(p)));
    uint8_t previous[REGION];
    memcpy(previous, g_backing, sizeof(previous));
    g_media.fault.fail_read_off = 0;
    irr_journal_t recovered;
    irr_journal_init(&recovered, &g_media, 0, REGION);
    TEST_ASSERT_EQUAL_UINT32(0, irr_journal_recover(&recovered));
    TEST_ASSERT_FALSE(recovered.ready);
    TEST_ASSERT_EQUAL_INT(IRR_JOURNAL_ERR_MEDIA, recovered.status);
    TEST_ASSERT_EQUAL_UINT64(0, irr_journal_append(&recovered, IRR_JOURNAL_KIND_OP_START,
                                                  p, sizeof(p)));
    TEST_ASSERT_EQUAL_MEMORY(previous, g_backing, sizeof(previous));
}

static void test_duplicate_sequence_and_sparse_tail_are_corrupt(void)
{
    reset_backing();
    irr_journal_t j;
    init_journal(&j);
    const uint8_t p[] = {1};
    TEST_ASSERT_EQUAL_UINT64(1, irr_journal_append(&j, IRR_JOURNAL_KIND_OP_START, p, sizeof(p)));
    TEST_ASSERT_TRUE(irr_journal_encode(g_backing + j.head, REGION - j.head, 1,
                                        IRR_JOURNAL_KIND_OP_START, p, sizeof(p)) > 0);
    TEST_ASSERT_EQUAL_UINT32(1, irr_journal_recover(&j));
    TEST_ASSERT_FALSE(j.ready);
    TEST_ASSERT_EQUAL_INT(IRR_JOURNAL_ERR_CORRUPT, j.status);

    reset_backing();
    g_backing[REGION - 1] = 0; /* corruption after a long erased span */
    irr_journal_init(&j, &g_media, 0, REGION);
    TEST_ASSERT_EQUAL_UINT32(0, irr_journal_recover(&j));
    TEST_ASSERT_FALSE(j.ready);
    TEST_ASSERT_EQUAL_INT(IRR_JOURNAL_ERR_CORRUPT, j.status);
}

static void test_rejects_invalid_geometry_and_sequence_wrap(void)
{
    reset_backing();
    irr_journal_t j;
    irr_journal_init(&j, &g_media, UINT32_MAX, REGION);
    TEST_ASSERT_EQUAL_UINT32(0, irr_journal_recover(&j));
    TEST_ASSERT_EQUAL_INT(IRR_JOURNAL_ERR_ARGUMENT, j.status);
    TEST_ASSERT_FALSE(j.ready);
    irr_media_init(&g_media, IRR_MEDIA_NOR, g_backing, REGION, 16);
    irr_journal_init(&j, &g_media, 0, REGION);
    TEST_ASSERT_EQUAL_UINT32(0, irr_journal_recover(&j));
    TEST_ASSERT_FALSE(j.ready); /* cannot erase records inside a flash page */

    reset_backing();
    init_journal(&j);
    const uint8_t p[] = {1};
    j.next_seq = UINT64_MAX;
    TEST_ASSERT_EQUAL_UINT64(0, irr_journal_append(&j, IRR_JOURNAL_KIND_OP_START, p, sizeof(p)));
    TEST_ASSERT_EQUAL_INT(IRR_JOURNAL_ERR_SEQUENCE, j.status);
    TEST_ASSERT_EQUAL_UINT64(UINT64_MAX, j.next_seq);
    TEST_ASSERT_EQUAL_UINT32(0, j.head);
}

static void test_every_torn_record_prefix_requires_safe_recovery(void)
{
    const uint8_t p[] = {1, 2};
    for (uint32_t cut = 0; cut < IRR_JOURNAL_HEADER_SIZE + sizeof(p) + IRR_JOURNAL_CRC_SIZE;
         cut++) {
        reset_backing();
        irr_journal_t j;
        init_journal(&j);
        TEST_ASSERT_EQUAL_UINT64(1, irr_journal_append(&j, IRR_JOURNAL_KIND_OP_START,
                                                      p, sizeof(p)));
        uint8_t prefix[IRR_JOURNAL_HEADER_SIZE + sizeof(p) + IRR_JOURNAL_CRC_SIZE];
        memcpy(prefix, g_backing, sizeof(prefix));
        g_media.fault.tear_write_after = cut;
        TEST_ASSERT_EQUAL_UINT64(0, irr_journal_append(&j, IRR_JOURNAL_KIND_OP_COMMIT,
                                                      p, sizeof(p)));
        TEST_ASSERT_FALSE(j.ready);
        TEST_ASSERT_EQUAL_MEMORY(prefix, g_backing, sizeof(prefix));
        TEST_ASSERT_EQUAL_UINT32(1, irr_journal_recover(&j));
        if (cut == 0) {
            TEST_ASSERT_TRUE(j.ready); /* no bytes of the next record were written */
            TEST_ASSERT_EQUAL_UINT64(2, j.next_seq);
        } else {
            TEST_ASSERT_FALSE(j.ready);
            TEST_ASSERT_EQUAL_INT(IRR_JOURNAL_ERR_CORRUPT, j.status);
            TEST_ASSERT_EQUAL_UINT64(0, irr_journal_append(&j, IRR_JOURNAL_KIND_OP_START,
                                                          p, sizeof(p)));
        }
    }
}

typedef struct {
    uint8_t working[REGION];
    uint8_t durable[REGION];
    bool discard_writes;
    bool fail_sync;
    bool persist_on_failure;
    uint32_t syncs;
} durable_backend_t;

static int durable_read(void *ctx, uint32_t off, uint8_t *dst, uint32_t len)
{
    durable_backend_t *b = ctx;
    memcpy(dst, b->working + off, len);
    return IRR_MEDIA_OK;
}

static int durable_write(void *ctx, uint32_t off, const uint8_t *src, uint32_t len)
{
    durable_backend_t *b = ctx;
    if (!b->discard_writes) {
        memcpy(b->working + off, src, len);
    }
    return IRR_MEDIA_OK;
}

static int durable_erase(void *ctx, uint32_t off, uint32_t len)
{
    durable_backend_t *b = ctx;
    memset(b->working + off, 0xFF, len);
    return IRR_MEDIA_OK;
}

static int durable_sync(void *ctx)
{
    durable_backend_t *b = ctx;
    b->syncs++;
    if (!b->fail_sync || b->persist_on_failure) {
        memcpy(b->durable, b->working, REGION);
    }
    return b->fail_sync ? IRR_MEDIA_ERR_FAULT : IRR_MEDIA_OK;
}

static const irr_media_ops_t durable_ops = {
    durable_read, durable_write, durable_erase, durable_sync
};

static void setup_durable_backend(durable_backend_t *b, irr_media_t *media,
                                   irr_journal_t *j)
{
    memset(b, 0, sizeof(*b));
    memset(b->working, 0xFF, REGION);
    memset(b->durable, 0xFF, REGION);
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK,
                         irr_media_init_backend(media, IRR_MEDIA_FRAM, &durable_ops,
                                                 b, REGION, 1));
    irr_journal_init(j, media, 0, REGION);
    TEST_ASSERT_EQUAL_UINT32(0, irr_journal_recover(j));
    TEST_ASSERT_TRUE(j->ready);
}

static void test_append_success_has_synced_bytes_after_power_loss(void)
{
    durable_backend_t b;
    irr_media_t media;
    irr_journal_t j;
    setup_durable_backend(&b, &media, &j);
    const uint8_t p[] = {4, 5};
    TEST_ASSERT_EQUAL_UINT64(1, irr_journal_append(&j, IRR_JOURNAL_KIND_OP_START, p, sizeof(p)));
    TEST_ASSERT_EQUAL_UINT32(2, b.syncs); /* recovery barrier, then append barrier */
    uint64_t seq = 0;
    TEST_ASSERT_TRUE(irr_journal_decode(b.durable, REGION, &seq, NULL, NULL, NULL) > 0);
    TEST_ASSERT_EQUAL_UINT64(1, seq);
    memcpy(b.working, b.durable, REGION); /* lose all unsynced state */
    irr_journal_init(&j, &media, 0, REGION);
    TEST_ASSERT_EQUAL_UINT32(1, irr_journal_recover(&j));
    TEST_ASSERT_TRUE(j.ready);
    TEST_ASSERT_EQUAL_UINT64(2, j.next_seq);
}

static void test_failed_sync_may_or_may_not_have_persisted(void)
{
    for (int persisted = 0; persisted <= 1; persisted++) {
        durable_backend_t b;
        irr_media_t media;
        irr_journal_t j;
        setup_durable_backend(&b, &media, &j);
        b.fail_sync = true;
        b.persist_on_failure = persisted != 0;
        const uint8_t p[] = {4};
        TEST_ASSERT_EQUAL_UINT64(0, irr_journal_append(&j, IRR_JOURNAL_KIND_OP_START,
                                                      p, sizeof(p)));
        TEST_ASSERT_FALSE(j.ready);
        memcpy(b.working, b.durable, REGION); /* simulated crash */
        b.fail_sync = false;
        irr_journal_init(&j, &media, 0, REGION);
        TEST_ASSERT_EQUAL_UINT32((uint32_t)persisted, irr_journal_recover(&j));
        TEST_ASSERT_TRUE(j.ready);
        TEST_ASSERT_EQUAL_UINT64((uint64_t)persisted + 1, j.next_seq);
    }
}

static void test_readback_and_missing_sync_cannot_fabricate_success(void)
{
    durable_backend_t b;
    irr_media_t media;
    irr_journal_t j;
    setup_durable_backend(&b, &media, &j);
    b.discard_writes = true;
    const uint8_t p[] = {4};
    TEST_ASSERT_EQUAL_UINT64(0, irr_journal_append(&j, IRR_JOURNAL_KIND_OP_START, p, sizeof(p)));
    TEST_ASSERT_FALSE(j.ready);
    TEST_ASSERT_EQUAL_INT(IRR_JOURNAL_ERR_MEDIA, j.status);

    irr_media_ops_t no_sync = durable_ops;
    no_sync.sync = NULL;
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK,
                         irr_media_init_backend(&media, IRR_MEDIA_FRAM, &no_sync,
                                                 &b, REGION, 1));
    irr_journal_init(&j, &media, 0, REGION);
    TEST_ASSERT_EQUAL_UINT32(0, irr_journal_recover(&j));
    TEST_ASSERT_FALSE(j.ready);
    TEST_ASSERT_EQUAL_INT(IRR_JOURNAL_ERR_MEDIA, j.status);
}

static void test_record_validation_does_not_publish_invalid_fields(void)
{
    uint8_t buf[IRR_JOURNAL_HEADER_SIZE + IRR_JOURNAL_MAX_PAYLOAD + IRR_JOURNAL_CRC_SIZE];
    memset(buf, 0xAA, sizeof(buf));
    uint8_t before[sizeof(buf)];
    memcpy(before, buf, sizeof(buf));
    TEST_ASSERT_EQUAL_UINT32(0, irr_journal_encode(buf, sizeof(buf), 0,
                                                 IRR_JOURNAL_KIND_OP_START, NULL, 0));
    TEST_ASSERT_EQUAL_UINT32(0, irr_journal_encode(buf, sizeof(buf), UINT64_MAX,
                                                 IRR_JOURNAL_KIND_OP_START, NULL, 0));
    TEST_ASSERT_EQUAL_UINT32(0, irr_journal_encode(buf, sizeof(buf), 1, 255, NULL, 0));
    TEST_ASSERT_EQUAL_UINT32(0, irr_journal_encode(buf, sizeof(buf), 1,
                                                 IRR_JOURNAL_KIND_OP_START, NULL, 1));
    TEST_ASSERT_EQUAL_MEMORY(before, buf, sizeof(buf));

    uint32_t len = irr_journal_encode(buf, sizeof(buf), 1, IRR_JOURNAL_KIND_OP_START,
                                      NULL, 0);
    TEST_ASSERT_TRUE(len > 0);
    buf[len - 1] ^= 1; /* broken checksum must not publish decoded fields */
    uint64_t seq = 42;
    uint8_t kind = 42;
    uint8_t payload_len = 42;
    TEST_ASSERT_EQUAL_UINT32(0, irr_journal_decode(buf, len, &seq, &kind, NULL, &payload_len));
    TEST_ASSERT_EQUAL_UINT64(42, seq);
    TEST_ASSERT_EQUAL_UINT8(42, kind);
    TEST_ASSERT_EQUAL_UINT8(42, payload_len);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_append_and_recover);
    RUN_TEST(test_torn_tail_fences_further_appends);
    RUN_TEST(test_initialization_alone_cannot_overwrite_records);
    RUN_TEST(test_full_journal_rejects);
    RUN_TEST(test_oversized_payload_rejected);
    RUN_TEST(test_sync_failure_fences_and_retains_ambiguous_sequence);
    RUN_TEST(test_readback_failure_does_not_publish_success);
    RUN_TEST(test_unreadable_recovery_cannot_overwrite_prefix);
    RUN_TEST(test_duplicate_sequence_and_sparse_tail_are_corrupt);
    RUN_TEST(test_rejects_invalid_geometry_and_sequence_wrap);
    RUN_TEST(test_every_torn_record_prefix_requires_safe_recovery);
    RUN_TEST(test_append_success_has_synced_bytes_after_power_loss);
    RUN_TEST(test_failed_sync_may_or_may_not_have_persisted);
    RUN_TEST(test_readback_and_missing_sync_cannot_fabricate_success);
    RUN_TEST(test_record_validation_does_not_publish_invalid_fields);
    return UNITY_END();
}
