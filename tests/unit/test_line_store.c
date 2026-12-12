#include <string.h>
#include "unity.h"
#include "shared/data/line_store.h"

static uint8_t bytes[512];
static irr_media_t media;
static irr_line_store_t store;
static const uint32_t identities[4] = {0x12345678u, 0x87654321u, 100u, 400u};

/* Fault/round-trip fixtures use fixed serials, never persisted discovery slots. */
#define enabled(s, pc, line) irr_line_store_enabled_serial(s, identities[(pc) - 1], line)
#define enable(s, pc, line) irr_line_store_enable_serial(s, identities[(pc) - 1], line)
#define disable(s, pc, line) irr_line_store_disable_serial(s, identities[(pc) - 1], line)

void setUp(void)
{
    memset(bytes, 0xff, sizeof(bytes));
    irr_media_init(&media, IRR_MEDIA_FRAM, bytes, sizeof(bytes), 1);
}

void tearDown(void)
{
}

static void recover(void)
{
    irr_line_store_init(&store, &media, 0, sizeof(bytes));
    TEST_ASSERT_TRUE(irr_line_store_recover(&store));
}

static void enroll(void)
{
    recover();
    TEST_ASSERT_TRUE(irr_line_store_reconcile(&store, identities));
}

void test_line_store_defaults_disabled_and_round_trips(void)
{
    recover();
    TEST_ASSERT_TRUE(store.ready);
    TEST_ASSERT_FALSE(store.has_checkpoint);
    TEST_ASSERT_FALSE(irr_line_store_enabled(&store, 1, 0));
    TEST_ASSERT_FALSE(irr_line_store_enabled(&store, 4, 3));
    TEST_ASSERT_FALSE(irr_line_store_enabled(&store, 0, 0)); /* invalid pc */
    TEST_ASSERT_FALSE(irr_line_store_enabled(&store, 1, 4)); /* invalid line */
    TEST_ASSERT_TRUE(store.reconciliation_required);
    TEST_ASSERT_FALSE(enable(&store, 1, 0));
    TEST_ASSERT_FALSE(irr_line_store_save(&store));
    TEST_ASSERT_TRUE(irr_line_store_reconcile(&store, identities));

    TEST_ASSERT_TRUE(enable(&store, 1, 0));
    TEST_ASSERT_TRUE(store.has_checkpoint);
    TEST_ASSERT_TRUE(enable(&store, 1, 1));
    TEST_ASSERT_TRUE(disable(&store, 1, 0));
    TEST_ASSERT_FALSE(enabled(&store, 1, 0));
    TEST_ASSERT_TRUE(enabled(&store, 1, 1));

    recover(); /* re-read the persisted checkpoint */
    TEST_ASSERT_TRUE(store.has_checkpoint);
    TEST_ASSERT_FALSE(enabled(&store, 1, 0));
    TEST_ASSERT_TRUE(enabled(&store, 1, 1));
    TEST_ASSERT_FALSE(enabled(&store, 2, 0));

    TEST_ASSERT_TRUE(enable(&store, 1, 0));
    TEST_ASSERT_TRUE(enabled(&store, 1, 0));
    recover();
    TEST_ASSERT_TRUE(enabled(&store, 1, 0));
}

void test_line_store_corrupt_checkpoint_fails_recovery(void)
{
    enroll();
    TEST_ASSERT_TRUE(disable(&store, 1, 2));
    bytes[IRR_JOURNAL_HEADER_SIZE] = 9u; /* corrupt the schema byte of the payload */
    TEST_ASSERT_FALSE(irr_line_store_recover(&store));
    TEST_ASSERT_FALSE(store.ready);
    TEST_ASSERT_FALSE(store.has_checkpoint);
    TEST_ASSERT_FALSE(enabled(&store, 1, 0));
}

void test_line_store_unready_never_authorizes_or_writes(void)
{
    irr_line_store_init(&store, &media, 0, sizeof(bytes));
    memset(store.mask, 0x0f, sizeof(store.mask));
    TEST_ASSERT_FALSE(enabled(&store, 1, 0));
    TEST_ASSERT_FALSE(enable(&store, 1, 0));
    TEST_ASSERT_FALSE(disable(&store, 1, 0));
    TEST_ASSERT_FALSE(irr_line_store_save(&store));
    TEST_ASSERT_EQUAL_HEX8(0xff, bytes[0]);
    enroll();
    TEST_ASSERT_TRUE(enable(&store, 1, 0));
    store.journal.ready = false;
    TEST_ASSERT_FALSE(enabled(&store, 1, 0));
    TEST_ASSERT_FALSE(enable(&store, 2, 0));
    TEST_ASSERT_FALSE(disable(&store, 2, 0));
}

void test_line_store_rejects_all_unrecognized_checkpoint_content(void)
{
    for (unsigned variant = 0; variant < 8; ++variant) {
        memset(bytes, 0xff, sizeof(bytes));
        enroll();
        TEST_ASSERT_TRUE(enable(&store, 1, 0));
        uint8_t payload[IRR_LINE_STORE_PAYLOAD_SIZE + 1] = {2, 0, 0, 0, 1, 0, 0, 0, 15};
        uint8_t kind = IRR_JOURNAL_KIND_CHECKPOINT;
        uint8_t len = IRR_LINE_STORE_PAYLOAD_SIZE;
        if (variant == 0) kind = IRR_JOURNAL_KIND_OP_START;
        if (variant == 1) --len;
        if (variant == 2) ++len;
        if (variant == 3) payload[0] = 3;
        if (variant == 4) payload[1] = 1;
        if (variant == 5) payload[3] = 1;
        if (variant == 6) payload[8] = 0x10;
        if (variant == 7) payload[2] = 1;
        TEST_ASSERT_NOT_EQUAL(0, irr_journal_append(&store.journal, kind, payload, len));
        TEST_ASSERT_FALSE(irr_line_store_recover(&store));
        TEST_ASSERT_FALSE(store.ready);
        TEST_ASSERT_FALSE(store.has_checkpoint);
        TEST_ASSERT_FALSE(enabled(&store, 1, 0));
        TEST_ASSERT_FALSE(enable(&store, 1, 0));
    }
}

void test_line_store_failed_enables_fence_authorization(void)
{
    for (unsigned fault = 0; fault < 6; ++fault) {
        memset(bytes, 0xff, sizeof(bytes));
        irr_fault_reset(&media.fault);
        enroll();
        TEST_ASSERT_TRUE(enable(&store, 2, 0));
        uint32_t head = store.journal.head;
        if (fault == 0) media.fault.fail_erase_off = head;
        if (fault == 1) media.fault.fail_write_off = head;
        if (fault == 2) media.fault.tear_write_after = 5;
        if (fault == 3) media.fault.fail_sync = true;
        if (fault == 4) media.fault.fail_read_off = head;
        if (fault == 5) store.journal.region_size = head;
        TEST_ASSERT_FALSE(enable(&store, 1, 0));
        TEST_ASSERT_EQUAL_HEX8(0, store.mask[0]);
        TEST_ASSERT_FALSE(store.ready);
        TEST_ASSERT_FALSE(enabled(&store, 1, 0));
        TEST_ASSERT_FALSE(enabled(&store, 2, 0));
        TEST_ASSERT_FALSE(irr_line_store_save(&store));
        TEST_ASSERT_FALSE(enable(&store, 1, 0));
    }
}

void test_line_store_failed_disable_and_save_fence_authorization(void)
{
    enroll();
    TEST_ASSERT_TRUE(enable(&store, 1, 0));
    media.fault.fail_write_off = store.journal.head;
    TEST_ASSERT_FALSE(disable(&store, 1, 0));
    TEST_ASSERT_FALSE(store.ready);
    TEST_ASSERT_FALSE(enabled(&store, 1, 0));
    irr_fault_reset(&media.fault);
    recover(); /* Failed OFF was not durable: owner must retain its safety fault. */
    TEST_ASSERT_TRUE(enabled(&store, 1, 0));
    media.fault.fail_sync = true;
    TEST_ASSERT_FALSE(irr_line_store_save(&store));
    TEST_ASSERT_FALSE(enabled(&store, 1, 0));
}

void test_line_store_failed_recovery_is_closed(void)
{
    enroll();
    TEST_ASSERT_TRUE(enable(&store, 1, 0));
    media.fault.fail_read_off = 0;
    TEST_ASSERT_FALSE(irr_line_store_recover(&store));
    TEST_ASSERT_FALSE(enabled(&store, 1, 0));
    irr_fault_reset(&media.fault);
    media.fault.fail_sync = true;
    TEST_ASSERT_FALSE(irr_line_store_recover(&store));
    TEST_ASSERT_FALSE(enabled(&store, 1, 0));
    irr_fault_reset(&media.fault);
    recover();
    TEST_ASSERT_TRUE(enabled(&store, 1, 0));
}

void test_line_store_legacy_requires_explicit_off_reconciliation(void)
{
    uint8_t payload[IRR_LINE_STORE_LEGACY_PAYLOAD_SIZE] = {1, 0, 0, 0, 15, 5, 0, 8};
    recover();
    TEST_ASSERT_NOT_EQUAL(0, irr_journal_append(&store.journal,
        IRR_JOURNAL_KIND_CHECKPOINT, payload, sizeof(payload)));
    recover();
    TEST_ASSERT_TRUE(store.reconciliation_required);
    TEST_ASSERT_TRUE(store.has_checkpoint);
    TEST_ASSERT_FALSE(enabled(&store, 1, 3));
    TEST_ASSERT_FALSE(enable(&store, 1, 3));
    TEST_ASSERT_FALSE(irr_line_store_save(&store));
    TEST_ASSERT_EQUAL_UINT32(0, store.serial[0]);
    TEST_ASSERT_TRUE(irr_line_store_reconcile(&store, identities));
    TEST_ASSERT_FALSE(store.reconciliation_required);
    TEST_ASSERT_FALSE(enabled(&store, 1, 3));
    TEST_ASSERT_FALSE(enabled(&store, 2, 2));
    TEST_ASSERT_FALSE(enabled(&store, 4, 3));
    TEST_ASSERT_EQUAL_MEMORY(payload, bytes + IRR_JOURNAL_HEADER_SIZE, sizeof(payload));
    TEST_ASSERT_TRUE(enable(&store, 2, 2));
    recover();
    TEST_ASSERT_FALSE(store.reconciliation_required);
    TEST_ASSERT_TRUE(enabled(&store, 2, 2));
    TEST_ASSERT_FALSE(enabled(&store, 1, 3));
}

void test_line_store_every_torn_enable_is_closed(void)
{
    for (uint32_t cut = 0; cut < IRR_LINE_STORE_RECORD_SIZE; ++cut) {
        memset(bytes, 0xff, sizeof(bytes));
        irr_fault_reset(&media.fault);
        enroll();
        TEST_ASSERT_TRUE(enable(&store, 2, 0));
        media.fault.tear_write_after = cut;
        TEST_ASSERT_FALSE(enable(&store, 1, 0));
        TEST_ASSERT_FALSE(enabled(&store, 1, 0));
        irr_fault_reset(&media.fault);
        irr_line_store_init(&store, &media, 0, sizeof(bytes));
        bool recovered = irr_line_store_recover(&store);
        TEST_ASSERT_EQUAL(cut == 0u, recovered);
        TEST_ASSERT_FALSE(enabled(&store, 1, 0));
    }
}

void test_line_store_invalid_arguments_and_geometry_are_closed(void)
{
    TEST_ASSERT_FALSE(irr_line_store_enabled(NULL, 1, 0));
    TEST_ASSERT_FALSE(irr_line_store_recover(NULL));
    TEST_ASSERT_FALSE(irr_line_store_save(NULL));
    TEST_ASSERT_FALSE(irr_line_store_enable(NULL, 1, 0));
    TEST_ASSERT_FALSE(irr_line_store_disable(NULL, 1, 0));
    irr_line_store_init(&store, NULL, 0, sizeof(bytes));
    TEST_ASSERT_FALSE(irr_line_store_recover(&store));
    TEST_ASSERT_FALSE(irr_line_store_enabled(&store, 1, 0));
    irr_line_store_init(&store, &media, 1, sizeof(bytes));
    TEST_ASSERT_FALSE(irr_line_store_recover(&store));
    TEST_ASSERT_FALSE(irr_line_store_enabled(&store, 1, 0));
    recover();
    TEST_ASSERT_FALSE(irr_line_store_enable(&store, 0, 0));
    TEST_ASSERT_FALSE(irr_line_store_enable(&store, 5, 0));
    TEST_ASSERT_FALSE(irr_line_store_enable(&store, 1, 4));
    TEST_ASSERT_FALSE(irr_line_store_disable(&store, 0, 0));
    TEST_ASSERT_FALSE(irr_line_store_disable(&store, 5, 0));
    TEST_ASSERT_FALSE(irr_line_store_disable(&store, 1, 4));
    TEST_ASSERT_EQUAL_UINT32(0, store.journal.head);
    TEST_ASSERT_FALSE(irr_line_store_reconcile(NULL, identities));
    TEST_ASSERT_FALSE(irr_line_store_reconcile(&store, NULL));
    TEST_ASSERT_FALSE(irr_line_store_enabled_serial(NULL, 1, 0));
    TEST_ASSERT_FALSE(irr_line_store_enable_serial(NULL, 1, 0));
    TEST_ASSERT_FALSE(irr_line_store_disable_serial(NULL, 1, 0));
    TEST_ASSERT_TRUE(irr_line_store_reconcile(&store, identities));
    uint32_t head = store.journal.head;
    TEST_ASSERT_FALSE(irr_line_store_enable_serial(&store, 0, 0));
    TEST_ASSERT_FALSE(irr_line_store_enable_serial(&store, 1, 0));
    TEST_ASSERT_FALSE(irr_line_store_enable_serial(&store, identities[0], 4));
    TEST_ASSERT_FALSE(irr_line_store_disable_serial(&store, 0, 0));
    TEST_ASSERT_FALSE(irr_line_store_disable_serial(&store, 1, 0));
    TEST_ASSERT_FALSE(irr_line_store_disable_serial(&store, identities[0], 4));
    const uint32_t duplicate[4] = {1, 2, 1, 0};
    TEST_ASSERT_FALSE(irr_line_store_reconcile(&store, duplicate));
    TEST_ASSERT_EQUAL_UINT32(head, store.journal.head);
}

void test_line_store_serial_identity_survives_discovery_reordering(void)
{
    enroll();
    TEST_ASSERT_TRUE(enable(&store, 1, 0));
    TEST_ASSERT_TRUE(enable(&store, 2, 1));
    recover();
    const uint32_t discovered[4] = {identities[3], identities[1], identities[0], 999u};
    TEST_ASSERT_FALSE(irr_line_store_enabled_serial(&store, discovered[0], 0));
    TEST_ASSERT_TRUE(irr_line_store_enabled_serial(&store, discovered[1], 1));
    TEST_ASSERT_TRUE(irr_line_store_enabled_serial(&store, discovered[2], 0));
    TEST_ASSERT_FALSE(irr_line_store_enabled_serial(&store, discovered[3], 0));
    TEST_ASSERT_FALSE(irr_line_store_enable_serial(&store, discovered[3], 0));
    TEST_ASSERT_EQUAL_HEX8(2, bytes[IRR_JOURNAL_HEADER_SIZE]);
    const uint8_t serial_le[4] = {0x78, 0x56, 0x34, 0x12};
    TEST_ASSERT_EQUAL_MEMORY(serial_le, bytes + IRR_JOURNAL_HEADER_SIZE + 4, 4);
}

void test_line_store_reconciliation_replaces_identity_without_inheriting_enables(void)
{
    enroll();
    TEST_ASSERT_TRUE(enable(&store, 1, 0));
    TEST_ASSERT_TRUE(enable(&store, 2, 1));
    const uint32_t replacement[4] = {999u, identities[1], 0u, 0u};
    TEST_ASSERT_TRUE(irr_line_store_reconcile(&store, replacement));
    TEST_ASSERT_FALSE(enabled(&store, 1, 0));
    TEST_ASSERT_FALSE(enabled(&store, 2, 1));
    TEST_ASSERT_FALSE(irr_line_store_enabled_serial(&store, 999u, 0));
    TEST_ASSERT_FALSE(enable(&store, 1, 0));
    TEST_ASSERT_TRUE(irr_line_store_enable_serial(&store, 999u, 0));
    recover();
    TEST_ASSERT_TRUE(irr_line_store_enabled_serial(&store, 999u, 0));
    TEST_ASSERT_FALSE(enabled(&store, 1, 0));
    TEST_ASSERT_FALSE(enabled(&store, 2, 1));
    TEST_ASSERT_TRUE(irr_line_store_reconcile(&store, replacement));
    TEST_ASSERT_FALSE(irr_line_store_enabled_serial(&store, 999u, 0));
}

void test_line_store_slot_apis_never_authorize_even_when_serial_equals_slot(void)
{
    const uint32_t small_serials[4] = {1, 2, 3, 4};
    recover();
    TEST_ASSERT_TRUE(irr_line_store_reconcile(&store, small_serials));
    TEST_ASSERT_TRUE(irr_line_store_enable_serial(&store, 1, 0));
    uint32_t head = store.journal.head;
    TEST_ASSERT_FALSE(irr_line_store_enabled(&store, 1, 0));
    TEST_ASSERT_FALSE(irr_line_store_enable(&store, 1, 0));
    TEST_ASSERT_FALSE(irr_line_store_disable(&store, 1, 0));
    TEST_ASSERT_EQUAL_UINT32(head, store.journal.head);
    TEST_ASSERT_TRUE(irr_line_store_enabled_serial(&store, 1, 0));
}

void test_line_store_rejects_duplicate_unbound_and_downgrade_records(void)
{
    for (unsigned variant = 0; variant < 5; ++variant) {
        memset(bytes, 0xff, sizeof(bytes));
        enroll();
        TEST_ASSERT_TRUE(enable(&store, 1, 0));
        uint8_t payload[IRR_LINE_STORE_PAYLOAD_SIZE] = {2, 0, 0, 0, 1, 0, 0, 0, 1};
        uint8_t len = sizeof(payload);
        if (variant == 0) payload[9] = 1; /* Duplicate serial. */
        if (variant == 1) payload[4] = 0; /* Enable with no serial. */
        if (variant >= 2) { /* Downgrade, malformed legacy mask, wrong legacy length. */
            payload[0] = 1;
            len = IRR_LINE_STORE_LEGACY_PAYLOAD_SIZE;
            if (variant == 3) payload[7] = 0x10;
            if (variant == 4) ++len;
        }
        TEST_ASSERT_NOT_EQUAL(0, irr_journal_append(&store.journal,
            IRR_JOURNAL_KIND_CHECKPOINT, payload, len));
        TEST_ASSERT_FALSE(irr_line_store_recover(&store));
        TEST_ASSERT_FALSE(enabled(&store, 1, 0));
        TEST_ASSERT_EQUAL_UINT32(0, store.serial[0]);
        TEST_ASSERT_FALSE(irr_line_store_reconcile(&store, identities));
    }
}

void test_line_store_every_torn_legacy_reconciliation_is_closed(void)
{
    for (uint32_t cut = 0; cut < IRR_LINE_STORE_RECORD_SIZE; ++cut) {
        memset(bytes, 0xff, sizeof(bytes));
        irr_fault_reset(&media.fault);
        recover();
        const uint8_t legacy[IRR_LINE_STORE_LEGACY_PAYLOAD_SIZE] = {1, 0, 0, 0, 15, 15, 15, 15};
        TEST_ASSERT_NOT_EQUAL(0, irr_journal_append(&store.journal,
            IRR_JOURNAL_KIND_CHECKPOINT, legacy, sizeof(legacy)));
        recover();
        media.fault.tear_write_after = cut;
        TEST_ASSERT_FALSE(irr_line_store_reconcile(&store, identities));
        TEST_ASSERT_FALSE(store.ready);
        TEST_ASSERT_FALSE(enabled(&store, 1, 0));
        TEST_ASSERT_EQUAL_UINT32(0, store.serial[0]);
        irr_fault_reset(&media.fault);
        irr_line_store_init(&store, &media, 0, sizeof(bytes));
        TEST_ASSERT_EQUAL(cut == 0u, irr_line_store_recover(&store));
        TEST_ASSERT_TRUE(store.reconciliation_required);
        TEST_ASSERT_FALSE(enabled(&store, 1, 0));
    }
}

void test_line_store_failed_reconciliation_fences_existing_authority(void)
{
    for (unsigned fault = 0; fault < 6; ++fault) {
        memset(bytes, 0xff, sizeof(bytes));
        irr_fault_reset(&media.fault);
        enroll();
        TEST_ASSERT_TRUE(enable(&store, 1, 0));
        uint32_t head = store.journal.head;
        if (fault == 0) media.fault.fail_erase_off = head;
        if (fault == 1) media.fault.fail_write_off = head;
        if (fault == 2) media.fault.tear_write_after = 5;
        if (fault == 3) media.fault.fail_sync = true;
        if (fault == 4) media.fault.fail_read_off = head;
        if (fault == 5) store.journal.region_size = head;
        TEST_ASSERT_FALSE(irr_line_store_reconcile(&store, identities));
        TEST_ASSERT_FALSE(store.ready);
        TEST_ASSERT_FALSE(enabled(&store, 1, 0));
    }
}

void test_line_store_failed_reconciliation_recovery_does_not_prove_durable_off(void)
{
    enroll();
    TEST_ASSERT_TRUE(enable(&store, 1, 0));
    media.fault.fail_write_off = store.journal.head;
    TEST_ASSERT_FALSE(irr_line_store_reconcile(&store, identities));
    TEST_ASSERT_FALSE(enabled(&store, 1, 0));
    irr_fault_reset(&media.fault);
    recover(); /* Owner must retain failed-reconciliation safety fault. */
    TEST_ASSERT_TRUE(enabled(&store, 1, 0));
    media.fault.fail_sync = true;
    TEST_ASSERT_FALSE(irr_line_store_reconcile(&store, identities));
    TEST_ASSERT_FALSE(enabled(&store, 1, 0));
    irr_fault_reset(&media.fault);
    recover(); /* A complete unacknowledged reconciliation can be adopted. */
    TEST_ASSERT_FALSE(store.reconciliation_required);
    TEST_ASSERT_FALSE(enabled(&store, 1, 0));
}

void test_line_store_unused_entries_and_full_width_serial_round_trip(void)
{
    const uint32_t sparse[4] = {0, UINT32_MAX, 0, 0};
    const uint32_t empty[4] = {0};
    recover();
    TEST_ASSERT_TRUE(irr_line_store_reconcile(&store, sparse));
    TEST_ASSERT_TRUE(irr_line_store_enable_serial(&store, UINT32_MAX, 3));
    recover();
    TEST_ASSERT_TRUE(irr_line_store_enabled_serial(&store, UINT32_MAX, 3));
    TEST_ASSERT_FALSE(irr_line_store_enabled_serial(&store, 0, 3));
    TEST_ASSERT_TRUE(irr_line_store_reconcile(&store, empty));
    recover();
    TEST_ASSERT_FALSE(store.reconciliation_required);
    TEST_ASSERT_FALSE(irr_line_store_enabled_serial(&store, UINT32_MAX, 3));
    TEST_ASSERT_FALSE(irr_line_store_enable_serial(&store, UINT32_MAX, 3));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_line_store_defaults_disabled_and_round_trips);
    RUN_TEST(test_line_store_corrupt_checkpoint_fails_recovery);
    RUN_TEST(test_line_store_unready_never_authorizes_or_writes);
    RUN_TEST(test_line_store_rejects_all_unrecognized_checkpoint_content);
    RUN_TEST(test_line_store_failed_enables_fence_authorization);
    RUN_TEST(test_line_store_failed_disable_and_save_fence_authorization);
    RUN_TEST(test_line_store_failed_recovery_is_closed);
    RUN_TEST(test_line_store_legacy_requires_explicit_off_reconciliation);
    RUN_TEST(test_line_store_every_torn_enable_is_closed);
    RUN_TEST(test_line_store_invalid_arguments_and_geometry_are_closed);
    RUN_TEST(test_line_store_serial_identity_survives_discovery_reordering);
    RUN_TEST(test_line_store_reconciliation_replaces_identity_without_inheriting_enables);
    RUN_TEST(test_line_store_slot_apis_never_authorize_even_when_serial_equals_slot);
    RUN_TEST(test_line_store_rejects_duplicate_unbound_and_downgrade_records);
    RUN_TEST(test_line_store_every_torn_legacy_reconciliation_is_closed);
    RUN_TEST(test_line_store_failed_reconciliation_fences_existing_authority);
    RUN_TEST(test_line_store_failed_reconciliation_recovery_does_not_prove_durable_off);
    RUN_TEST(test_line_store_unused_entries_and_full_width_serial_round_trip);
    return UNITY_END();
}
