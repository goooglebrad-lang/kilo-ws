// Requirements: FLS-T-002
#include "unity.h"

#include <string.h>

#include "shared/data/config_store.h"

void setUp(void) {}
void tearDown(void) {}

#define BACKING_SIZE (IRR_CONFIG_SLOT_SIZE * 2u)

static void setup_a(uint8_t *backing, irr_media_t *media, irr_config_store_t *cs)
{
    memset(backing, 0xFF, BACKING_SIZE);
    irr_media_init(media, IRR_MEDIA_FRAM, backing, BACKING_SIZE, 1);
    irr_config_store_init(cs, media, 0, IRR_CONFIG_SLOT_SIZE);
    const uint8_t a[4] = {'A', 'A', 'A', 'A'};
    TEST_ASSERT_EQUAL_INT(0, irr_config_store_commit(cs, 1, a, 4));
}

static void test_commit_recover_roundtrip(void)
{
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_config_store_t cs;
    setup_a(backing, &media, &cs);

    const uint8_t b[4] = {'B', 'B', 'B', 'B'};
    TEST_ASSERT_EQUAL_INT(0, irr_config_store_commit(&cs, 1, b, 4));

    /* Fresh recover over the same medium. */
    irr_config_store_t cs2;
    irr_config_store_init(&cs2, &media, 0, IRR_CONFIG_SLOT_SIZE);
    TEST_ASSERT_EQUAL_INT(0, irr_config_store_recover(&cs2));
    TEST_ASSERT_EQUAL_UINT32(2, cs2.last_commit);
    TEST_ASSERT_EQUAL_INT(1, cs2.active_slot);

    uint16_t version = 0;
    uint16_t len = 0;
    uint8_t out[4];
    TEST_ASSERT_EQUAL_INT(0, irr_config_store_load(&cs2, &version, out, sizeof(out), &len));
    TEST_ASSERT_EQUAL_UINT16(1, version);
    TEST_ASSERT_EQUAL_UINT16(4, len);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(b, out, 4);
}

static void test_interruption_torn_write_matrix(void)
{
    const uint32_t tear_points[] = {0, 4, 8, 12, 16, 18};
    const uint8_t a[4] = {'A', 'A', 'A', 'A'};
    const uint8_t b[4] = {'B', 'B', 'B', 'B'};

    for (size_t t = 0; t < sizeof(tear_points) / sizeof(tear_points[0]); t++) {
        uint8_t backing[BACKING_SIZE];
        irr_media_t media;
        irr_config_store_t cs;
        setup_a(backing, &media, &cs);

        media.fault.tear_write_after = tear_points[t];
        TEST_ASSERT_EQUAL_INT(-1, irr_config_store_commit(&cs, 1, b, 4));

        irr_config_store_t cs2;
        irr_config_store_init(&cs2, &media, 0, IRR_CONFIG_SLOT_SIZE);
        TEST_ASSERT_EQUAL_INT(0, irr_config_store_recover(&cs2));
        TEST_ASSERT_EQUAL_INT(0, cs2.active_slot);

        uint16_t len = 0;
        uint8_t out[4];
        TEST_ASSERT_EQUAL_INT(0, irr_config_store_load(&cs2, NULL, out, sizeof(out), &len));
        TEST_ASSERT_EQUAL_UINT8_ARRAY(a, out, 4);
    }
}

static void test_interruption_erase_fault(void)
{
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_config_store_t cs;
    setup_a(backing, &media, &cs);

    media.fault.fail_erase_off = IRR_CONFIG_SLOT_SIZE; /* inactive slot B */
    const uint8_t b[4] = {'B', 'B', 'B', 'B'};
    TEST_ASSERT_EQUAL_INT(-1, irr_config_store_commit(&cs, 1, b, 4));

    irr_config_store_t cs2;
    irr_config_store_init(&cs2, &media, 0, IRR_CONFIG_SLOT_SIZE);
    TEST_ASSERT_EQUAL_INT(0, irr_config_store_recover(&cs2));
    TEST_ASSERT_EQUAL_INT(0, cs2.active_slot);
}

static void test_reopen_after_restart(void)
{
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_config_store_t cs;
    setup_a(backing, &media, &cs);

    const uint8_t b[4] = {'B', 'B', 'B', 'B'};
    TEST_ASSERT_EQUAL_INT(0, irr_config_store_commit(&cs, 1, b, 4));

    /* Simulate restart: brand-new media + store structs over the same backing
     * buffer; no in-memory state survives. */
    irr_media_t media2;
    irr_config_store_t cs3;
    irr_media_init(&media2, IRR_MEDIA_FRAM, backing, BACKING_SIZE, 1);
    irr_config_store_init(&cs3, &media2, 0, IRR_CONFIG_SLOT_SIZE);
    TEST_ASSERT_EQUAL_INT(0, irr_config_store_recover(&cs3));
    TEST_ASSERT_EQUAL_UINT32(2, cs3.last_commit);

    uint16_t len = 0;
    uint8_t out[4];
    TEST_ASSERT_EQUAL_INT(0, irr_config_store_load(&cs3, NULL, out, sizeof(out), &len));
    TEST_ASSERT_EQUAL_UINT8_ARRAY(b, out, 4);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_commit_recover_roundtrip);
    RUN_TEST(test_interruption_torn_write_matrix);
    RUN_TEST(test_interruption_erase_fault);
    RUN_TEST(test_reopen_after_restart);
    return UNITY_END();
}
