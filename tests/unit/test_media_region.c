// Requirements: FLS-T-009
#include <stdint.h>
#include <string.h>

#include "shared/data/media_region.h"
#include "shared/control/journal.h"
#include "unity.h"

static uint8_t bytes[8192], replacement[8192];
static irr_media_t media;
static irr_layout_store_t layout;
static irr_layout_workspace_t workspace;

void setUp(void)
{
    memset(bytes, 0xff, sizeof(bytes));
    irr_media_init(&media, IRR_MEDIA_FRAM, bytes, sizeof(bytes), 1);
    TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_OK, irr_layout_store_init(&layout, &media, 0, 512));
}
void tearDown(void) {}

static void provision(irr_media_kind_t kind, uint32_t erase_size)
{
    irr_media_init(&media, kind, bytes, sizeof(bytes), erase_size);
    TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_OK, irr_layout_store_init(&layout, &media, 0, 512));
    TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_EMPTY, irr_layout_recover(&layout, &workspace));
    irr_layout_region_t regions[] = {
        {10, IRR_LAYOUT_ESSENTIAL, 1024, 2048, erase_size},
        {20, 0, 4096, 4096, erase_size},
    };
    if (kind == IRR_MEDIA_FRAM) regions[0].flags |= IRR_LAYOUT_BYTE_JOURNAL;
    TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_OK,
        irr_layout_provision(&layout, regions, 2, &workspace, NULL));
}

static void test_binding_requires_verified_known_region_and_is_not_redirectable(void)
{
    irr_media_region_t r;
    irr_media_region_init(&r);
    irr_media_region_t before = r;
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_UNAVAILABLE, irr_media_region_bind(&r, &layout, 10));
    TEST_ASSERT_EQUAL_MEMORY(&before, &r, sizeof(r));
    provision(IRR_MEDIA_FRAM, 1);
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_BOUNDS, irr_media_region_bind(&r, &layout, 99));
    TEST_ASSERT_EQUAL_MEMORY(&before, &r, sizeof(r));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_region_bind(&r, &layout, 10));
    TEST_ASSERT_TRUE(irr_media_region_valid(&r));
    before = r;
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ARG, irr_media_region_bind(&r, &layout, 20));
    TEST_ASSERT_EQUAL_MEMORY(&before, &r, sizeof(r));
}

static void test_region_offsets_bounds_and_metadata_isolation(void)
{
    provision(IRR_MEDIA_FRAM, 1);
    uint8_t metadata[1024];
    memcpy(metadata, bytes, sizeof(metadata));
    irr_media_region_t r;
    irr_media_region_init(&r);
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_region_bind(&r, &layout, 10));
    const uint8_t value[] = {1, 2, 3, 4};
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_write(&r.media, 2044, value, sizeof(value)));
    TEST_ASSERT_EQUAL_MEMORY(value, bytes + 1024 + 2044, sizeof(value));
    uint8_t out[4] = {0};
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_read(&r.media, 2044, out, sizeof(out)));
    TEST_ASSERT_EQUAL_MEMORY(value, out, sizeof(out));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_BOUNDS, irr_media_write(&r.media, 2045, value, sizeof(value)));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_BOUNDS, irr_media_read(&r.media, UINT32_MAX, out, 1));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_BOUNDS, irr_media_erase(&r.media, 0, UINT32_MAX));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_erase(&r.media, 2044, sizeof(value)));
    TEST_ASSERT_EQUAL_HEX8(0xff, bytes[3071]);
    TEST_ASSERT_EQUAL_HEX8(0xff, bytes[3072]);
    TEST_ASSERT_EQUAL_MEMORY(metadata, bytes, sizeof(metadata));
    for (size_t i = 4096; i < sizeof(bytes); ++i) TEST_ASSERT_EQUAL_HEX8(0xff, bytes[i]);
}

static void test_storage_physics_and_backend_errors_are_preserved(void)
{
    provision(IRR_MEDIA_SD, 512);
    irr_media_region_t r;
    irr_media_region_init(&r);
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_region_bind(&r, &layout, 10));
    uint8_t block[512] = {0};
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ALIGN, irr_media_write(&r.media, 1, block, 512));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ALIGN, irr_media_write(&r.media, 0, block, 1));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ALIGN, irr_media_erase(&r.media, 0, 1));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_write(&r.media, 0, block, 512));
    media.fault.fail_read_off = 1024;
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_FAULT, irr_media_read(&r.media, 0, block, 512));
    media.fault.fail_sync = true;
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_FAULT, irr_media_sync(&r.media));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_sync(&r.media));

    irr_media_region_close(&r);
    memset(bytes, 0xff, sizeof(bytes));
    provision(IRR_MEDIA_NOR, 256);
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_region_bind(&r, &layout, 10));
    uint8_t zero = 0, one = 1;
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_write(&r.media, 0, &zero, 1));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_PROGRAM, irr_media_write(&r.media, 0, &one, 1));
}

static void test_refresh_and_recovery_require_explicit_rebinding(void)
{
    provision(IRR_MEDIA_FRAM, 1);
    irr_media_region_t r;
    irr_media_region_init(&r);
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_region_bind(&r, &layout, 10));
    uint64_t generation = layout.snapshot.generation;
    TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_ERR_CAS,
        irr_layout_refresh(&layout, generation + 1, &workspace, NULL));
    TEST_ASSERT_TRUE(irr_media_region_valid(&r));
    TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_OK,
        irr_layout_refresh(&layout, generation, &workspace, NULL));
    TEST_ASSERT_FALSE(irr_media_region_valid(&r));
    uint8_t out = 0x55;
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_UNAVAILABLE, irr_media_read(&r.media, 0, &out, 1));
    TEST_ASSERT_EQUAL_HEX8(0x55, out);
    irr_media_region_close(&r);
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_region_bind(&r, &layout, 10));
    TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_OK, irr_layout_recover(&layout, &workspace));
    TEST_ASSERT_FALSE(irr_media_region_valid(&r)); /* same persisted generation, new verification */
}

static void test_ambiguous_write_fences_views_even_when_old_generation_recovers(void)
{
    provision(IRR_MEDIA_FRAM, 1);
    irr_media_region_t r;
    irr_media_region_init(&r);
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_region_bind(&r, &layout, 10));
    uint64_t generation = layout.snapshot.generation;
    media.fault.fail_write_off = 512;
    TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_ERR_IO,
        irr_layout_refresh(&layout, generation, &workspace, NULL));
    uint8_t value = 1;
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_UNAVAILABLE, irr_media_write(&r.media, 0, &value, 1));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_UNAVAILABLE, irr_media_erase(&r.media, 0, 1));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_UNAVAILABLE, irr_media_sync(&r.media));
    TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_OK, irr_layout_recover(&layout, &workspace));
    TEST_ASSERT_EQUAL_UINT64(generation, layout.snapshot.generation);
    TEST_ASSERT_FALSE(irr_media_region_valid(&r));
    irr_media_region_close(&r);
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_region_bind(&r, &layout, 10));
}

static void test_parent_replacement_and_close_do_not_retarget_a_view(void)
{
    provision(IRR_MEDIA_FRAM, 1);
    irr_media_region_t r;
    irr_media_region_init(&r);
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_region_bind(&r, &layout, 10));
    memset(replacement, 0xff, sizeof(replacement));
    irr_media_init(&media, IRR_MEDIA_FRAM, replacement, sizeof(replacement), 1);
    TEST_ASSERT_FALSE(irr_media_region_valid(&r));
    uint8_t value = 1;
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_UNAVAILABLE, irr_media_write(&r.media, 0, &value, 1));
    irr_media_region_close(&r);
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_UNAVAILABLE, irr_media_region_bind(&r, &layout, 10));
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_ARG, irr_media_read(&r.media, 0, &value, 1));
    for (size_t i = 0; i < sizeof(replacement); ++i) TEST_ASSERT_EQUAL_HEX8(0xff, replacement[i]);
}

static void test_store_reinit_cannot_resurrect_a_stale_view(void)
{
    provision(IRR_MEDIA_FRAM, 1);
    irr_media_region_t r;
    irr_media_region_init(&r);
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_region_bind(&r, &layout, 10));
    TEST_ASSERT_TRUE(irr_media_region_valid(&r));
    /* Re-initializing the store while a view borrows it is forbidden. Even if a
     * caller does it, a fresh verification epoch must not reproduce the pinned
     * value, so the old view stays unavailable rather than silently retargeting. */
    TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_OK, irr_layout_store_init(&layout, &media, 0, 512));
    TEST_ASSERT_FALSE(irr_media_region_valid(&r));
    uint8_t value = 1;
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_ERR_UNAVAILABLE, irr_media_write(&r.media, 0, &value, 1));
    TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_OK, irr_layout_recover(&layout, &workspace));
    TEST_ASSERT_FALSE(irr_media_region_valid(&r));
    irr_media_region_close(&r);
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_region_bind(&r, &layout, 10));
    TEST_ASSERT_TRUE(irr_media_region_valid(&r));
}

static void test_journal_append_cannot_escape_its_manifest_region(void)
{
    provision(IRR_MEDIA_FRAM, 1);
    irr_media_region_t r;
    irr_media_region_init(&r);
    TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_region_bind(&r, &layout, 10));
    irr_journal_t journal;
    irr_journal_init(&journal, &r.media, 0, r.media.size);
    TEST_ASSERT_EQUAL_UINT32(0, irr_journal_recover(&journal));
    TEST_ASSERT_TRUE(journal.ready);
    const uint8_t payload[] = {1, 2, 3};
    TEST_ASSERT_EQUAL_UINT64(1,
        irr_journal_append(&journal, IRR_JOURNAL_KIND_CHECKPOINT, payload, sizeof(payload)));
    TEST_ASSERT_EQUAL_HEX8(0xff, bytes[1023]);
    TEST_ASSERT_NOT_EQUAL_HEX8(0xff, bytes[1024]);
    TEST_ASSERT_EQUAL_HEX8(0xff, bytes[3072]);
    TEST_ASSERT_EQUAL_HEX8(0xff, bytes[4096]);
    TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_OK,
        irr_layout_refresh(&layout, layout.snapshot.generation, &workspace, NULL));
    TEST_ASSERT_EQUAL_UINT64(0,
        irr_journal_append(&journal, IRR_JOURNAL_KIND_CHECKPOINT, payload, sizeof(payload)));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_binding_requires_verified_known_region_and_is_not_redirectable);
    RUN_TEST(test_region_offsets_bounds_and_metadata_isolation);
    RUN_TEST(test_storage_physics_and_backend_errors_are_preserved);
    RUN_TEST(test_refresh_and_recovery_require_explicit_rebinding);
    RUN_TEST(test_ambiguous_write_fences_views_even_when_old_generation_recovers);
    RUN_TEST(test_parent_replacement_and_close_do_not_retarget_a_view);
    RUN_TEST(test_store_reinit_cannot_resurrect_a_stale_view);
    RUN_TEST(test_journal_append_cannot_escape_its_manifest_region);
    return UNITY_END();
}
