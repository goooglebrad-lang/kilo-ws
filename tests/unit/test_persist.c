// Requirements: FLS-T-008
#include "unity.h"

#include <string.h>

#include "shared/data/persist.h"

void setUp(void) {}
void tearDown(void) {}

static void init_store(uint8_t *backing, irr_media_t *media, irr_config_store_t *cs)
{
    memset(backing, 0xFF, 2u * IRR_CONFIG_SLOT_SIZE);
    irr_media_init(media, IRR_MEDIA_FRAM, backing, 2u * IRR_CONFIG_SLOT_SIZE, 1u);
    irr_config_store_init(cs, media, 0, IRR_CONFIG_SLOT_SIZE);
}

static void test_pack_unpack_roundtrip(void)
{
    irr_persist_state_t s;
    irr_persist_state_default(&s);
    memcpy(s.serial, "WC-123", 6u);
    s.calibration_revision = 5u;
    s.water_available_ul = 999u;
    s.water_estimate_valid = true;
    s.time_valid = true;
    s.counters.pump_cycles = 42u;
    s.counters.lifetime_volume_ul = 100000u;

    uint8_t blob[IRR_PERSIST_BLOB_SIZE];
    TEST_ASSERT_EQUAL_UINT16(IRR_PERSIST_BLOB_SIZE,
                             irr_persist_pack(&s, blob, sizeof(blob)));

    irr_persist_state_t out;
    TEST_ASSERT_TRUE(irr_persist_unpack(blob, IRR_PERSIST_BLOB_SIZE, &out));
    TEST_ASSERT_EQUAL_STRING("WC-123", out.serial);
    TEST_ASSERT_EQUAL_UINT32(5, out.calibration_revision);
    TEST_ASSERT_EQUAL_UINT64(999, out.water_available_ul);
    TEST_ASSERT_TRUE(out.water_estimate_valid);
    TEST_ASSERT_TRUE(out.time_valid);
    TEST_ASSERT_EQUAL_UINT32(42, out.counters.pump_cycles);
    TEST_ASSERT_EQUAL_UINT64(100000, out.counters.lifetime_volume_ul);
    TEST_ASSERT_TRUE(out.identity_valid);
}

static void test_save_load_roundtrip(void)
{
    uint8_t backing[2u * IRR_CONFIG_SLOT_SIZE];
    irr_media_t media;
    irr_config_store_t cs;
    init_store(backing, &media, &cs);

    irr_persist_state_t s;
    irr_persist_state_default(&s);
    memcpy(s.serial, "PC-999", 6u);
    s.calibration_revision = 3u;
    s.counters.valve_cycles = 77u;
    TEST_ASSERT_EQUAL_INT(0, irr_persist_save(&cs, &s));

    /* New store struct over the same medium (reboot). */
    irr_config_store_t cs2;
    irr_config_store_init(&cs2, &media, 0, IRR_CONFIG_SLOT_SIZE);
    irr_persist_state_t out;
    TEST_ASSERT_EQUAL_INT(0, irr_persist_load(&cs2, &out));
    TEST_ASSERT_TRUE(out.identity_valid);
    TEST_ASSERT_EQUAL_UINT32(3, out.calibration_revision);
    TEST_ASSERT_EQUAL_UINT32(77, out.counters.valve_cycles);
}

static void test_media_loss_returns_defaults(void)
{
    uint8_t backing[2u * IRR_CONFIG_SLOT_SIZE];
    irr_media_t media;
    irr_config_store_t cs;
    init_store(backing, &media, &cs);

    /* Nothing committed: recovery finds no valid slot. */
    irr_persist_state_t out;
    TEST_ASSERT_EQUAL_INT(-1, irr_persist_load(&cs, &out));
    TEST_ASSERT_FALSE(out.identity_valid); /* not fabricated */
    TEST_ASSERT_EQUAL_UINT32(0, out.calibration_revision);
    TEST_ASSERT_EQUAL_UINT64(0, out.counters.lifetime_volume_ul);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_pack_unpack_roundtrip);
    RUN_TEST(test_save_load_roundtrip);
    RUN_TEST(test_media_loss_returns_defaults);
    return UNITY_END();
}
