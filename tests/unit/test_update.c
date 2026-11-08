// Requirements: SYS-T-012
#include "unity.h"

#include <string.h>

#include "shared/comm/hash.h"
#include "shared/data/update.h"

void setUp(void) {}
void tearDown(void) {}

#define STAGE_OFF (2u * IRR_CONFIG_SLOT_SIZE)
#define STAGE_SIZE 64u
#define BACKING_SIZE (STAGE_OFF + STAGE_SIZE)

static void setup(uint8_t *backing, irr_media_t *media, irr_config_store_t *store,
                  irr_update_t *u, uint32_t role, bool updatable)
{
    memset(backing, 0xFF, BACKING_SIZE);
    irr_media_init(media, IRR_MEDIA_FRAM, backing, BACKING_SIZE, 1u);
    irr_config_store_init(store, media, 0, IRR_CONFIG_SLOT_SIZE);
    irr_update_init(u, store, media, STAGE_OFF, STAGE_SIZE, role, updatable);
    irr_update_set_maintenance(u, true);
}

static uint32_t hash_bytes(const uint8_t *d, uint32_t n)
{
    return irr_crc32(d, (size_t)n);
}

static void test_begin_requires_maintenance(void)
{
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_config_store_t store;
    irr_update_t u;
    setup(backing, &media, &store, &u, IRR_UPDATE_ROLE_PC, true);
    irr_update_set_maintenance(&u, false);

    irr_manifest_t m = {IRR_UPDATE_ROLE_PC, 2u, 4u, 0u};
    TEST_ASSERT_EQUAL_INT(IRR_UPDATE_ERR_MAINTENANCE, irr_update_begin(&u, &m));
}

static void test_unavailable_role(void)
{
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_config_store_t store;
    irr_update_t u;
    setup(backing, &media, &store, &u, IRR_UPDATE_ROLE_WC_PSU, false);

    irr_manifest_t m = {IRR_UPDATE_ROLE_WC_PSU, 2u, 4u, 0u};
    TEST_ASSERT_EQUAL_INT(IRR_UPDATE_ERR_UNAVAILABLE, irr_update_begin(&u, &m));
    TEST_ASSERT_EQUAL_INT(IRR_UPDATE_ST_UNAVAILABLE, irr_update_state(&u));
}

static void test_wrong_role(void)
{
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_config_store_t store;
    irr_update_t u;
    setup(backing, &media, &store, &u, IRR_UPDATE_ROLE_PC, true);

    irr_manifest_t m = {IRR_UPDATE_ROLE_VC, 2u, 4u, 0u};
    TEST_ASSERT_EQUAL_INT(IRR_UPDATE_ERR_ROLE, irr_update_begin(&u, &m));
    TEST_ASSERT_EQUAL_INT(IRR_UPDATE_ST_REJECTED, irr_update_state(&u));
}

static void test_wrong_version_or_length(void)
{
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_config_store_t store;
    irr_update_t u;
    setup(backing, &media, &store, &u, IRR_UPDATE_ROLE_PC, true);

    irr_manifest_t v0 = {IRR_UPDATE_ROLE_PC, 0u, 4u, 0u};
    TEST_ASSERT_EQUAL_INT(IRR_UPDATE_ERR_VERSION, irr_update_begin(&u, &v0));

    irr_update_reject(&u);
    irr_manifest_t len0 = {IRR_UPDATE_ROLE_PC, 2u, 0u, 0u};
    TEST_ASSERT_EQUAL_INT(IRR_UPDATE_ERR_LENGTH, irr_update_begin(&u, &len0));

    irr_update_reject(&u);
    irr_manifest_t big = {IRR_UPDATE_ROLE_PC, 2u, STAGE_SIZE + 1u, 0u};
    TEST_ASSERT_EQUAL_INT(IRR_UPDATE_ERR_LENGTH, irr_update_begin(&u, &big));
}

static void test_full_transfer_activate(void)
{
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_config_store_t store;
    irr_update_t u;
    setup(backing, &media, &store, &u, IRR_UPDATE_ROLE_PC, true);

    uint8_t image[4] = {0x11, 0x22, 0x33, 0x44};
    irr_manifest_t m = {IRR_UPDATE_ROLE_PC, 3u, 4u, hash_bytes(image, 4u)};
    TEST_ASSERT_EQUAL_INT(IRR_UPDATE_OK, irr_update_begin(&u, &m));
    TEST_ASSERT_EQUAL_INT(IRR_UPDATE_ST_STAGING, irr_update_state(&u));
    TEST_ASSERT_TRUE(irr_update_in_progress(&u));

    TEST_ASSERT_EQUAL_INT(IRR_UPDATE_OK, irr_update_chunk(&u, image, 4u));
    TEST_ASSERT_EQUAL_UINT32(4u, irr_update_received(&u));

    TEST_ASSERT_EQUAL_INT(IRR_UPDATE_OK, irr_update_finalize(&u));
    TEST_ASSERT_EQUAL_INT(IRR_UPDATE_ST_VERIFIED, irr_update_state(&u));

    TEST_ASSERT_EQUAL_INT(IRR_UPDATE_OK, irr_update_activate(&u));
    TEST_ASSERT_EQUAL_INT(IRR_UPDATE_ST_ACTIVE, irr_update_state(&u));
    TEST_ASSERT_FALSE(irr_update_in_progress(&u));
}

static void test_wrong_image_hash(void)
{
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_config_store_t store;
    irr_update_t u;
    setup(backing, &media, &store, &u, IRR_UPDATE_ROLE_PC, true);

    uint8_t image[4] = {0x11, 0x22, 0x33, 0x44};
    /* Manifest declares the wrong content hash. */
    irr_manifest_t m = {IRR_UPDATE_ROLE_PC, 3u, 4u, 0xDEADBEEFu};
    TEST_ASSERT_EQUAL_INT(IRR_UPDATE_OK, irr_update_begin(&u, &m));
    TEST_ASSERT_EQUAL_INT(IRR_UPDATE_OK, irr_update_chunk(&u, image, 4u));
    TEST_ASSERT_EQUAL_INT(IRR_UPDATE_ERR_HASH, irr_update_finalize(&u));
    TEST_ASSERT_EQUAL_INT(IRR_UPDATE_ST_REJECTED, irr_update_state(&u));
}

static void test_interruption_resume(void)
{
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_config_store_t store;
    irr_update_t u;
    setup(backing, &media, &store, &u, IRR_UPDATE_ROLE_WC_CCU, true);

    uint8_t image[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    irr_manifest_t m = {IRR_UPDATE_ROLE_WC_CCU, 5u, 8u, hash_bytes(image, 8u)};
    TEST_ASSERT_EQUAL_INT(IRR_UPDATE_OK, irr_update_begin(&u, &m));
    TEST_ASSERT_EQUAL_INT(IRR_UPDATE_OK, irr_update_chunk(&u, image, 4u));

    /* Reboot: a brand-new struct over the same medium. */
    irr_update_t u2;
    irr_update_init(&u2, &store, &media, STAGE_OFF, STAGE_SIZE, IRR_UPDATE_ROLE_WC_CCU, true);
    irr_update_recover(&u2);
    TEST_ASSERT_EQUAL_INT(IRR_UPDATE_ST_STAGING, irr_update_state(&u2));
    TEST_ASSERT_EQUAL_UINT32(4u, irr_update_received(&u2));

    TEST_ASSERT_EQUAL_INT(IRR_UPDATE_OK, irr_update_chunk(&u2, image + 4u, 4u));
    TEST_ASSERT_EQUAL_INT(IRR_UPDATE_OK, irr_update_finalize(&u2));
    TEST_ASSERT_EQUAL_INT(IRR_UPDATE_OK, irr_update_activate(&u2));
    TEST_ASSERT_EQUAL_INT(IRR_UPDATE_ST_ACTIVE, irr_update_state(&u2));
}

static void test_failed_chunk_does_not_advance(void)
{
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_config_store_t store;
    irr_update_t u;
    setup(backing, &media, &store, &u, IRR_UPDATE_ROLE_PC, true);

    uint8_t image[4] = {1, 2, 3, 4};
    irr_manifest_t m = {IRR_UPDATE_ROLE_PC, 2u, 4u, hash_bytes(image, 4u)};
    TEST_ASSERT_EQUAL_INT(IRR_UPDATE_OK, irr_update_begin(&u, &m));

    /* Torn write on the first chunk. */
    media.fault.tear_write_after = 2;
    TEST_ASSERT_EQUAL_INT(IRR_UPDATE_ERR_MEDIA, irr_update_chunk(&u, image, 4u));
    TEST_ASSERT_EQUAL_UINT32(0u, irr_update_received(&u)); /* retransmit is safe */
    TEST_ASSERT_EQUAL_INT(IRR_UPDATE_ST_STAGING, irr_update_state(&u));

    /* Retransmit the same chunk succeeds. */
    TEST_ASSERT_EQUAL_INT(IRR_UPDATE_OK, irr_update_chunk(&u, image, 4u));
    TEST_ASSERT_EQUAL_UINT32(4u, irr_update_received(&u));
}

static void test_reject_clears_durable_state(void)
{
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_config_store_t store;
    irr_update_t u;
    setup(backing, &media, &store, &u, IRR_UPDATE_ROLE_PC, true);

    uint8_t image[4] = {1, 2, 3, 4};
    irr_manifest_t m = {IRR_UPDATE_ROLE_PC, 2u, 4u, hash_bytes(image, 4u)};
    TEST_ASSERT_EQUAL_INT(IRR_UPDATE_OK, irr_update_begin(&u, &m));
    irr_update_reject(&u);

    /* Reboot: nothing durable should remain. */
    irr_update_t u2;
    irr_update_init(&u2, &store, &media, STAGE_OFF, STAGE_SIZE, IRR_UPDATE_ROLE_PC, true);
    irr_update_recover(&u2);
    TEST_ASSERT_EQUAL_INT(IRR_UPDATE_ST_IDLE, irr_update_state(&u2));
}

static void test_begin_after_active_is_busy(void)
{
    uint8_t backing[BACKING_SIZE];
    irr_media_t media;
    irr_config_store_t store;
    irr_update_t u;
    setup(backing, &media, &store, &u, IRR_UPDATE_ROLE_PC, true);

    uint8_t image[4] = {1, 2, 3, 4};
    irr_manifest_t m = {IRR_UPDATE_ROLE_PC, 2u, 4u, hash_bytes(image, 4u)};
    irr_update_begin(&u, &m);
    irr_update_chunk(&u, image, 4u);
    irr_update_finalize(&u);
    irr_update_activate(&u);

    irr_manifest_t m2 = {IRR_UPDATE_ROLE_PC, 3u, 4u, hash_bytes(image, 4u)};
    TEST_ASSERT_EQUAL_INT(IRR_UPDATE_ERR_BUSY, irr_update_begin(&u, &m2));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_begin_requires_maintenance);
    RUN_TEST(test_unavailable_role);
    RUN_TEST(test_wrong_role);
    RUN_TEST(test_wrong_version_or_length);
    RUN_TEST(test_full_transfer_activate);
    RUN_TEST(test_wrong_image_hash);
    RUN_TEST(test_interruption_resume);
    RUN_TEST(test_failed_chunk_does_not_advance);
    RUN_TEST(test_reject_clears_durable_state);
    RUN_TEST(test_begin_after_active_is_busy);
    return UNITY_END();
}
