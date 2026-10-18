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

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_init_unarmed);
    RUN_TEST(test_stage_commit_armed);
    RUN_TEST(test_reconcile_fault_falls_back_unarmed);
    RUN_TEST(test_unarm_persists);
    return UNITY_END();
}
