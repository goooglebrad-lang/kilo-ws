// Requirements: FLS-T-003
#include "unity.h"

#include <string.h>

#include "shared/data/revision.h"

void setUp(void) {}
void tearDown(void) {}

#define BACKING_SIZE (IRR_CONFIG_SLOT_SIZE * 2u)

static void setup(irr_media_t *media, irr_config_store_t *cs, irr_revision_t *rev,
                  uint8_t *backing)
{
    memset(backing, 0xFF, BACKING_SIZE);
    irr_media_init(media, IRR_MEDIA_FRAM, backing, BACKING_SIZE, 1);
    irr_config_store_init(cs, media, 0, IRR_CONFIG_SLOT_SIZE);
    irr_revision_init(rev, cs);
}

static void test_init_unarmed(void)
{
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_config_store_t cs;
    irr_revision_t rev;
    setup(&media, &cs, &rev, backing);
    TEST_ASSERT_EQUAL_UINT8(0, rev.armed);
    TEST_ASSERT_EQUAL_UINT32(0, rev.revision);
}

static void test_stage_commit_armed(void)
{
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_config_store_t cs;
    irr_revision_t rev;
    setup(&media, &cs, &rev, backing);

    const uint8_t cfg[4] = {'c', 'f', 'g', '!'};
    irr_revision_stage(&rev, 2, 1, cfg, 4);
    TEST_ASSERT_EQUAL_INT(0, irr_revision_commit(&rev));
    TEST_ASSERT_EQUAL_UINT8(1, rev.armed);
    TEST_ASSERT_EQUAL_UINT32(2, rev.revision);

    /* Fresh revision recovers the armed state from the medium. */
    irr_revision_t rev2;
    irr_revision_init(&rev2, &cs);
    TEST_ASSERT_EQUAL_UINT8(1, rev2.armed);
    TEST_ASSERT_EQUAL_UINT32(2, rev2.revision);
}

static void test_reconcile_fault_falls_back_unarmed(void)
{
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_config_store_t cs;
    irr_revision_t rev;
    setup(&media, &cs, &rev, backing);

    const uint8_t cfg[4] = {'c', 'f', 'g', '!'};
    irr_revision_stage(&rev, 3, 1, cfg, 4);

    /* Reconciliation reads back the active slot; fail that read. */
    media.fault.fail_read_off = 0;
    TEST_ASSERT_EQUAL_INT(-1, irr_revision_commit(&rev));
    TEST_ASSERT_EQUAL_UINT8(0, rev.armed);
}

static void test_unarm_persists(void)
{
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_config_store_t cs;
    irr_revision_t rev;
    setup(&media, &cs, &rev, backing);

    const uint8_t cfg[2] = {7, 8};
    irr_revision_stage(&rev, 5, 1, cfg, 2);
    TEST_ASSERT_EQUAL_INT(0, irr_revision_commit(&rev));
    TEST_ASSERT_EQUAL_UINT8(1, rev.armed);

    irr_revision_unarm(&rev);
    TEST_ASSERT_EQUAL_UINT8(0, rev.armed);

    irr_revision_t rev2;
    irr_revision_init(&rev2, &cs);
    TEST_ASSERT_EQUAL_UINT8(0, rev2.armed);
    TEST_ASSERT_EQUAL_UINT32(5, rev2.revision);
}

static void test_oversized_payload_rejected(void)
{
    /* F21: the public pack must reject a length above IRR_REVISION_DATA_MAX
     * instead of overflowing the caller's fixed buffer. */
    uint8_t out[IRR_CONFIG_MAX_SIZE];
    uint8_t big[IRR_REVISION_DATA_MAX + 1u];
    memset(big, 0xAA, sizeof(big));
    TEST_ASSERT_EQUAL_UINT16(0,
                             irr_revision_blob_pack(out, 1, 1, big,
                                                    (uint8_t)(IRR_REVISION_DATA_MAX + 1u)));

    /* The exact maximum is accepted. */
    TEST_ASSERT_EQUAL_UINT16((uint16_t)(5u + IRR_REVISION_DATA_MAX),
                             irr_revision_blob_pack(out, 1, 1, big,
                                                    IRR_REVISION_DATA_MAX));
}

static void test_stage_rejects_oversized_without_mutating_state(void)
{
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_config_store_t cs;
    irr_revision_t rev;
    setup(&media, &cs, &rev, backing);

    uint8_t big[IRR_REVISION_DATA_MAX + 1u];
    memset(big, 0xBB, sizeof(big));
    const uint8_t valid[] = {1, 2, 3};
    TEST_ASSERT_TRUE(irr_revision_stage(&rev, 8, 0, valid, sizeof(valid)));
    irr_revision_t previous = rev;
    TEST_ASSERT_FALSE(irr_revision_stage(&rev, 9, 1, big,
                                         (uint8_t)(IRR_REVISION_DATA_MAX + 1u)));
    TEST_ASSERT_EQUAL_MEMORY(&previous, &rev, sizeof(rev));
    TEST_ASSERT_FALSE(irr_revision_stage(&rev, 9, 1, NULL, 1));
    TEST_ASSERT_FALSE(irr_revision_stage(&rev, 9, 2, valid, sizeof(valid)));
    TEST_ASSERT_EQUAL_MEMORY(&previous, &rev, sizeof(rev));
    TEST_ASSERT_EQUAL_INT(0, irr_revision_commit(&rev));
    TEST_ASSERT_EQUAL_UINT32(8, rev.revision);
    TEST_ASSERT_EQUAL_UINT8(0, rev.armed);
}

static void test_unpack_validates_length_before_narrowing(void)
{
    /* 261 - 5 wraps to zero if narrowed to uint8_t before validation. */
    uint8_t blob[261] = {0};
    blob[4] = 1;
    uint32_t revision = 42;
    uint8_t armed = 0;
    uint8_t len = 7;
    TEST_ASSERT_FALSE(irr_revision_blob_unpack(blob, sizeof(blob), &revision,
                                              &armed, NULL, &len));
    TEST_ASSERT_EQUAL_UINT32(42, revision);
    TEST_ASSERT_EQUAL_UINT8(0, armed);
    TEST_ASSERT_EQUAL_UINT8(7, len);
}

static void test_invalid_stage_cannot_create_a_commit(void)
{
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_config_store_t cs;
    irr_revision_t rev;
    setup(&media, &cs, &rev, backing);
    TEST_ASSERT_FALSE(irr_revision_stage(&rev, 9, 1, NULL, 1));
    TEST_ASSERT_FALSE(rev.has_staged);
    TEST_ASSERT_EQUAL_INT(-1, irr_revision_commit(&rev));
    TEST_ASSERT_EQUAL_UINT8(0, rev.armed);
    TEST_ASSERT_TRUE(irr_revision_stage(&rev, 9, 0, NULL, 0));
    TEST_ASSERT_EQUAL_INT(0, irr_revision_commit(&rev));
}

static void test_unknown_schema_cannot_arm_on_recovery(void)
{
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_config_store_t cs;
    irr_revision_t rev;
    setup(&media, &cs, &rev, backing);
    const uint8_t data[] = {1, 2, 3};
    uint8_t blob[IRR_CONFIG_MAX_SIZE];
    uint16_t len = irr_revision_blob_pack(blob, 8, 1, data, sizeof(data));
    TEST_ASSERT_EQUAL_INT(0, irr_config_store_commit(&cs, 2, blob, len));
    irr_revision_init(&rev, &cs);
    TEST_ASSERT_EQUAL_UINT8(0, rev.armed);
    TEST_ASSERT_EQUAL_UINT32(0, rev.revision);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_init_unarmed);
    RUN_TEST(test_stage_commit_armed);
    RUN_TEST(test_reconcile_fault_falls_back_unarmed);
    RUN_TEST(test_unarm_persists);
    RUN_TEST(test_oversized_payload_rejected);
    RUN_TEST(test_stage_rejects_oversized_without_mutating_state);
    RUN_TEST(test_unpack_validates_length_before_narrowing);
    RUN_TEST(test_invalid_stage_cannot_create_a_commit);
    RUN_TEST(test_unknown_schema_cannot_arm_on_recovery);
    return UNITY_END();
}
