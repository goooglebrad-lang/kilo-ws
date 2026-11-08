// Requirements: FLS-T-010
#include "unity.h"

#include <string.h>

#include "shared/control/journal.h"
#include "shared/data/media.h"
#include "shared/data/operation_store.h"

void setUp(void) {}
void tearDown(void) {}

#define REGION 4096u
static uint8_t g_backing[REGION];
static irr_media_t g_media;

static void reset_media(void)
{
    memset(g_backing, 0xFF, sizeof(g_backing));
    irr_media_init(&g_media, IRR_MEDIA_FRAM, g_backing, sizeof(g_backing), 1u);
    irr_fault_reset(&g_media.fault);
}

static uint32_t reopen_store(irr_operation_store_t *store)
{
    irr_operation_store_init(store, &g_media, 0u, REGION);
    return irr_operation_store_recover(store);
}

static irr_operation_admission_t make_request(void)
{
    irr_operation_admission_t r;
    memset(&r, 0, sizeof(r));
    r.request.trigger = IRR_OP_TRIGGER_MANUAL;
    r.request.zone_id = 1u;
    r.request.expected_config_revision = 3u;
    r.request.requested_volume_ul = 5000u;
    r.request.window_start_us = 0;
    r.request.window_close_us = IRR_TIME_NEVER;
    r.request.expiry_us = 1000000;
    r.binding.pc_serial = 2u;
    r.binding.vc_serial = 1u;
    r.binding.physical_outlet = 3u;
    return r;
}

static irr_operation_result_t make_result(irr_operation_id_t id,
                                          irr_operation_outcome_t outcome,
                                          irr_time_us finished_us)
{
    irr_operation_result_t result;
    memset(&result, 0, sizeof(result));
    result.id = id;
    result.outcome = outcome;
    result.rejection = IRR_OP_REJECT_NONE;
    result.isolation_quality = (uint8_t)IRR_ISOLATION_MECHANICAL;
    result.finished_us = finished_us;
    return result;
}

/* Hand-encode the store's TERMINAL payload to exercise recovery validation
 * against records that the live API would refuse to produce. */
static uint64_t append_raw_terminal(irr_journal_t *journal, irr_operation_id_t id,
                                    irr_operation_outcome_t outcome,
                                    irr_operation_rejection_t rejection,
                                    uint64_t finished_us)
{
    uint8_t payload[44];
    memset(payload, 0, sizeof(payload));
    payload[0] = IRR_OPERATION_STORE_SCHEMA_VERSION;
    for (int i = 0; i < 8; i++) {
        payload[1 + i] = (uint8_t)((id >> (8 * i)) & 0xFFu);
        payload[36 + i] = (uint8_t)((finished_us >> (8 * i)) & 0xFFu);
    }
    payload[9] = (uint8_t)outcome;
    payload[10] = (uint8_t)rejection;
    payload[11] = (uint8_t)IRR_ISOLATION_MECHANICAL;
    return irr_journal_append(journal, IRR_JOURNAL_KIND_OP_TERMINAL, payload,
                              (uint8_t)sizeof(payload));
}

static void test_recovery_is_required_before_admission(void)
{
    reset_media();
    irr_operation_store_t store;
    irr_operation_store_init(&store, &g_media, 0u, REGION);

    uint8_t before[REGION];
    memcpy(before, g_backing, sizeof(before));
    irr_operation_admission_t request = make_request();
    irr_operation_id_t id = 99u;
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_ERR_NOT_RECOVERED,
        irr_operation_store_admit(&store, &request, 1000, &id, NULL));
    TEST_ASSERT_EQUAL_UINT64(99u, id);
    TEST_ASSERT_EQUAL_MEMORY(before, g_backing, sizeof(before));
}

static void test_admit_durably_allocates_ids_and_recovers(void)
{
    reset_media();
    irr_operation_store_t store;
    TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&store));
    TEST_ASSERT_TRUE(store.ready);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, store.status);

    irr_operation_admission_t request = make_request();
    irr_operation_id_t id = IRR_OPERATION_ID_NONE;
    irr_operation_view_t view;
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&store, &request, 1000, &id, &view));
    TEST_ASSERT_EQUAL_UINT64(1u, id);
    TEST_ASSERT_EQUAL_UINT64(1u, view.id);
    TEST_ASSERT_EQUAL_INT(IRR_OP_PHASE_QUEUED, view.phase);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_NONE, view.outcome);
    TEST_ASSERT_EQUAL_UINT64(5000u, view.requested_ul);
    TEST_ASSERT_EQUAL_UINT64(3u, view.effective_revision);
    TEST_ASSERT_EQUAL_UINT32(1u, irr_operation_store_active_count(&store));
    TEST_ASSERT_EQUAL_UINT64(2u, store.next_id);

    irr_operation_store_t recovered;
    TEST_ASSERT_EQUAL_UINT32(1u, reopen_store(&recovered));
    TEST_ASSERT_TRUE(recovered.ready);
    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, id, &entry));
    TEST_ASSERT_FALSE(entry.dispatch_intent);
    TEST_ASSERT_FALSE(entry.terminal_committed);
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_RECOVERY_CANCELLED_BEFORE_DISPATCH, entry.recovery);
    TEST_ASSERT_EQUAL_UINT64(2u, recovered.next_id);

    irr_operation_id_t next_id = IRR_OPERATION_ID_NONE;
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&recovered, &request, 1100, &next_id, NULL));
    TEST_ASSERT_EQUAL_UINT64(2u, next_id);
}

static void test_admit_rejects_invalid_expired_and_window(void)
{
    reset_media();
    irr_operation_store_t store;
    TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&store));

    irr_operation_admission_t request = make_request();
    request.request.requested_volume_ul = 0u;
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_ERR_ARGUMENT,
        irr_operation_store_admit(&store, &request, 1000, NULL, NULL));

    request = make_request();
    request.request.expiry_us = 1000;
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_ERR_EXPIRED,
        irr_operation_store_admit(&store, &request, 1000, NULL, NULL));

    request = make_request();
    request.request.window_start_us = 2000;
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_ERR_WINDOW,
        irr_operation_store_admit(&store, &request, 1000, NULL, NULL));

    request = make_request();
    request.request.window_start_us = 0;
    request.request.window_close_us = 500;
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_ERR_WINDOW,
        irr_operation_store_admit(&store, &request, 1000, NULL, NULL));

    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_active_count(&store));
    TEST_ASSERT_EQUAL_UINT64(1u, store.next_id);
    request = make_request();
    irr_operation_id_t id = IRR_OPERATION_ID_NONE;
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&store, &request, 1000, &id, NULL));
    TEST_ASSERT_EQUAL_UINT64(1u, id);
}

static void test_terminal_result_survives_recovery_and_id_not_reused(void)
{
    reset_media();
    irr_operation_store_t store;
    TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&store));

    irr_operation_admission_t request = make_request();
    irr_operation_id_t id = IRR_OPERATION_ID_NONE;
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&store, &request, 1000, &id, NULL));
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_OK,
        irr_operation_store_dispatch_intent(&store, id, IRR_OP_PHASE_PREPARING,
                                           2000, NULL));

    irr_operation_result_t result =
        make_result(id, IRR_OP_OUTCOME_SUCCESS, 3000);
    result.common_meter_ul = 1234u;
    result.estimated_destination_ul = 1200u;
    irr_operation_view_t view;
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_OK,
        irr_operation_store_finish(&store, &result, &view));
    TEST_ASSERT_EQUAL_INT(IRR_OP_PHASE_TERMINAL, view.phase);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_SUCCESS, view.outcome);
    TEST_ASSERT_EQUAL_UINT64(1234u, view.common_meter_ul);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_active_count(&store));

    irr_operation_store_t recovered;
    TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&recovered));
    TEST_ASSERT_TRUE(recovered.ready);
    TEST_ASSERT_EQUAL_UINT64(2u, recovered.next_id);
    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, id, &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_SUCCESS, entry.view.outcome);
    TEST_ASSERT_EQUAL_UINT64(1234u, entry.view.common_meter_ul);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_RECOVERY_NONE, entry.recovery);

    irr_operation_id_t next_id = IRR_OPERATION_ID_NONE;
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&recovered, &request, 1100, &next_id, NULL));
    TEST_ASSERT_EQUAL_UINT64(2u, next_id);
}

static void test_dispatch_intent_is_durable_and_blocks_recovered_redispatch(void)
{
    reset_media();
    irr_operation_store_t store;
    TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&store));

    irr_operation_admission_t request = make_request();
    irr_operation_id_t id = IRR_OPERATION_ID_NONE;
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&store, &request, 1000, &id, NULL));
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_OK,
        irr_operation_store_dispatch_intent(&store, id, IRR_OP_PHASE_PREPARING,
                                           2000, NULL));
    uint32_t records = store.journal.count;
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_OK,
        irr_operation_store_dispatch_intent(&store, id, IRR_OP_PHASE_PREPARING,
                                           2500, NULL));
    TEST_ASSERT_EQUAL_UINT32(records, store.journal.count);

    irr_operation_store_t recovered;
    TEST_ASSERT_EQUAL_UINT32(1u, reopen_store(&recovered));
    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, id, &entry));
    TEST_ASSERT_TRUE(entry.dispatch_intent);
    TEST_ASSERT_EQUAL_UINT64(2000u, entry.dispatch_intent_us);
    TEST_ASSERT_EQUAL_INT(IRR_OP_PHASE_PREPARING, entry.view.phase);
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_RECOVERY_UNCERTAIN_AFTER_DISPATCH, entry.recovery);
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_ERR_STATE,
        irr_operation_store_dispatch_intent(&recovered, id,
                                            IRR_OP_PHASE_OPENING, 3000, NULL));
}

static void test_recovered_admission_without_intent_is_cancelled(void)
{
    reset_media();
    irr_operation_store_t store;
    TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&store));

    irr_operation_admission_t request = make_request();
    irr_operation_id_t id = IRR_OPERATION_ID_NONE;
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&store, &request, 1000, &id, NULL));

    irr_operation_store_t recovered;
    TEST_ASSERT_EQUAL_UINT32(1u, reopen_store(&recovered));
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_ERR_STATE,
        irr_operation_store_dispatch_intent(&recovered, id,
                                            IRR_OP_PHASE_PREPARING, 2000, NULL));

    irr_operation_result_t result =
        make_result(id, IRR_OP_OUTCOME_CANCELLED, 4000);
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_OK,
        irr_operation_store_finish(&recovered, &result, NULL));
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_active_count(&recovered));

    irr_operation_store_t reconciled;
    TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&reconciled));
    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&reconciled, id, &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_CANCELLED, entry.view.outcome);
}

static void test_success_requires_dispatch_and_finish_is_single_shot(void)
{
    reset_media();
    irr_operation_store_t store;
    TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&store));

    irr_operation_admission_t request = make_request();
    irr_operation_id_t id = IRR_OPERATION_ID_NONE;
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&store, &request, 1000, &id, NULL));

    irr_operation_result_t result =
        make_result(id, IRR_OP_OUTCOME_SUCCESS, 3000);
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_ERR_STATE,
        irr_operation_store_finish(&store, &result, NULL));
    TEST_ASSERT_EQUAL_UINT32(1u, irr_operation_store_active_count(&store));

    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_OK,
        irr_operation_store_dispatch_intent(&store, id, IRR_OP_PHASE_STARTING,
                                           2000, NULL));
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_OK,
        irr_operation_store_finish(&store, &result, NULL));
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_active_count(&store));
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_ERR_STATE,
        irr_operation_store_finish(&store, &result, NULL));
}

static void test_active_capacity_is_bounded_and_terminal_frees_a_slot(void)
{
    reset_media();
    irr_operation_store_t store;
    TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&store));

    irr_operation_admission_t request = make_request();
    irr_operation_id_t ids[IRR_OPERATION_STORE_ACTIVE_CAPACITY];
    for (uint32_t i = 0; i < IRR_OPERATION_STORE_ACTIVE_CAPACITY; i++) {
        TEST_ASSERT_EQUAL_INT(
            IRR_OPERATION_STORE_OK,
            irr_operation_store_admit(&store, &request,
                                      (irr_time_us)(1000 + i), &ids[i], NULL));
        TEST_ASSERT_EQUAL_UINT64((uint64_t)(i + 1u), ids[i]);
    }
    TEST_ASSERT_EQUAL_UINT32(IRR_OPERATION_STORE_ACTIVE_CAPACITY,
                             irr_operation_store_active_count(&store));
    irr_operation_id_t rejected = IRR_OPERATION_ID_NONE;
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_ERR_FULL,
        irr_operation_store_admit(&store, &request, 2000, &rejected, NULL));
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_ID_NONE, rejected);

    irr_operation_result_t cancelled =
        make_result(ids[0], IRR_OP_OUTCOME_CANCELLED, 5000);
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_OK,
        irr_operation_store_finish(&store, &cancelled, NULL));
    TEST_ASSERT_EQUAL_UINT32(IRR_OPERATION_STORE_ACTIVE_CAPACITY - 1u,
                             irr_operation_store_active_count(&store));

    irr_operation_id_t next = IRR_OPERATION_ID_NONE;
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&store, &request, 2100, &next, NULL));
    TEST_ASSERT_EQUAL_UINT64(5u, next);
    TEST_ASSERT_EQUAL_UINT32(IRR_OPERATION_STORE_ACTIVE_CAPACITY,
                             irr_operation_store_active_count(&store));
}

static void test_oldest_terminal_entry_is_evicted_for_new_admission(void)
{
    reset_media();
    irr_operation_store_t store;
    TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&store));

    irr_operation_admission_t request = make_request();
    for (uint32_t i = 0; i < IRR_OPERATION_STORE_SLOTS; i++) {
        irr_operation_id_t id = IRR_OPERATION_ID_NONE;
        TEST_ASSERT_EQUAL_INT(
            IRR_OPERATION_STORE_OK,
            irr_operation_store_admit(&store, &request,
                                      (irr_time_us)(1000 + i), &id, NULL));
        TEST_ASSERT_EQUAL_INT(
            IRR_OPERATION_STORE_OK,
            irr_operation_store_dispatch_intent(&store, id,
                                                IRR_OP_PHASE_PREPARING,
                                                (irr_time_us)(2000 + i), NULL));
        irr_operation_result_t result =
            make_result(id, IRR_OP_OUTCOME_SUCCESS, (irr_time_us)(3000 + i));
        TEST_ASSERT_EQUAL_INT(
            IRR_OPERATION_STORE_OK,
            irr_operation_store_finish(&store, &result, NULL));
    }
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_active_count(&store));

    irr_operation_id_t next = IRR_OPERATION_ID_NONE;
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&store, &request, 4000, &next, NULL));
    TEST_ASSERT_EQUAL_UINT64((uint64_t)IRR_OPERATION_STORE_SLOTS + 1u, next);

    irr_operation_store_entry_t entry;
    TEST_ASSERT_FALSE(irr_operation_store_get(&store, 1u, &entry));
    TEST_ASSERT_TRUE(irr_operation_store_get(&store, next, &entry));
}

static void test_write_failure_does_not_admit_or_consume_an_id(void)
{
    reset_media();
    irr_operation_store_t store;
    TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&store));

    g_media.fault.fail_write_off = 0u;
    irr_operation_admission_t request = make_request();
    irr_operation_id_t id = IRR_OPERATION_ID_NONE;
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_ERR_STORAGE,
        irr_operation_store_admit(&store, &request, 1000, &id, NULL));
    TEST_ASSERT_FALSE(store.ready);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STORAGE, store.status);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_active_count(&store));
    TEST_ASSERT_EQUAL_UINT64(1u, store.next_id);

    irr_operation_store_t recovered;
    TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&recovered));
    TEST_ASSERT_TRUE(recovered.ready);
    TEST_ASSERT_EQUAL_UINT64(1u, recovered.next_id);
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&recovered, &request, 1200, &id, NULL));
    TEST_ASSERT_EQUAL_UINT64(1u, id);
}

static void test_ambiguous_sync_failure_may_leave_a_durable_admission(void)
{
    reset_media();
    irr_operation_store_t store;
    TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&store));

    g_media.fault.fail_sync = true;
    irr_operation_admission_t request = make_request();
    irr_operation_id_t id = IRR_OPERATION_ID_NONE;
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_ERR_STORAGE,
        irr_operation_store_admit(&store, &request, 1000, &id, NULL));
    TEST_ASSERT_FALSE(store.ready);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_active_count(&store));

    irr_operation_store_t recovered;
    TEST_ASSERT_EQUAL_UINT32(1u, reopen_store(&recovered));
    TEST_ASSERT_TRUE(recovered.ready);
    TEST_ASSERT_EQUAL_UINT64(2u, recovered.next_id);
    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, 1u, &entry));
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_RECOVERY_CANCELLED_BEFORE_DISPATCH, entry.recovery);
}

static void test_full_journal_rejects_admission_without_fencing(void)
{
    uint8_t backing[350]; /* three 110-byte v2 ADMIT records, not four */
    memset(backing, 0xFF, sizeof(backing));
    irr_media_t media;
    irr_media_init(&media, IRR_MEDIA_FRAM, backing, sizeof(backing), 1u);
    irr_operation_store_t store;
    irr_operation_store_init(&store, &media, 0u, (uint32_t)sizeof(backing));
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&store));
    TEST_ASSERT_TRUE(store.ready);

    irr_operation_admission_t request = make_request();
    for (uint32_t i = 0; i < 3u; i++) {
        irr_operation_id_t id = IRR_OPERATION_ID_NONE;
        TEST_ASSERT_EQUAL_INT(
            IRR_OPERATION_STORE_OK,
            irr_operation_store_admit(&store, &request,
                                      (irr_time_us)(1000 + i), &id, NULL));
        TEST_ASSERT_EQUAL_UINT64((uint64_t)(i + 1u), id);
    }
    TEST_ASSERT_EQUAL_UINT32(3u, irr_operation_store_active_count(&store));

    irr_operation_id_t id = IRR_OPERATION_ID_NONE;
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_ERR_FULL,
        irr_operation_store_admit(&store, &request, 2000, &id, NULL));
    TEST_ASSERT_TRUE(store.ready);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_FULL, store.status);
    TEST_ASSERT_EQUAL_INT(IRR_JOURNAL_ERR_FULL, store.journal.status);
    TEST_ASSERT_EQUAL_UINT32(3u, irr_operation_store_active_count(&store));

    irr_operation_store_t recovered;
    irr_operation_store_init(&recovered, &media, 0u, (uint32_t)sizeof(backing));
    TEST_ASSERT_EQUAL_UINT32(3u, irr_operation_store_recover(&recovered));
    TEST_ASSERT_TRUE(recovered.ready);
}

static void test_terminal_commit_full_fences_further_admission(void)
{
    uint8_t backing[160]; /* ADMIT + intent fit; terminal does not */
    memset(backing, 0xFF, sizeof(backing));
    irr_media_t media;
    irr_media_init(&media, IRR_MEDIA_FRAM, backing, sizeof(backing), 1u);
    irr_operation_store_t store;
    irr_operation_store_init(&store, &media, 0u, (uint32_t)sizeof(backing));
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&store));
    TEST_ASSERT_TRUE(store.ready);

    irr_operation_admission_t request = make_request();
    irr_operation_id_t id = IRR_OPERATION_ID_NONE;
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&store, &request, 0, &id, NULL));
    TEST_ASSERT_EQUAL_UINT64(1u, id);
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_OK,
        irr_operation_store_dispatch_intent(&store, id, IRR_OP_PHASE_STARTING,
                                            1, NULL));

    /* ADMIT + DISPATCH_INTENT fit; TERMINAL does not. A failed terminal commit
     * is ambiguous and must fence admission instead of silently continuing. */
    irr_operation_result_t result =
        make_result(id, IRR_OP_OUTCOME_SUCCESS, 2);
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_ERR_FULL,
        irr_operation_store_finish(&store, &result, NULL));
    TEST_ASSERT_FALSE(store.ready);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_FULL, store.status);
    TEST_ASSERT_EQUAL_UINT32(1u, irr_operation_store_active_count(&store));

    irr_operation_id_t next = IRR_OPERATION_ID_NONE;
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_ERR_FULL,
        irr_operation_store_admit(&store, &request, 3, &next, NULL));
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_ID_NONE, next);

    irr_operation_store_t recovered;
    irr_operation_store_init(&recovered, &media, 0u, (uint32_t)sizeof(backing));
    TEST_ASSERT_EQUAL_UINT32(1u, irr_operation_store_recover(&recovered));
    TEST_ASSERT_TRUE(recovered.ready);
    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, id, &entry));
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_RECOVERY_UNCERTAIN_AFTER_DISPATCH, entry.recovery);
}

static void test_foreign_record_kind_fences_the_store(void)
{
    reset_media();
    irr_journal_t journal;
    irr_journal_init(&journal, &g_media, 0u, REGION);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_journal_recover(&journal));
    const uint8_t payload[] = {1u};
    TEST_ASSERT_EQUAL_UINT64(1u, irr_journal_append(
                                    &journal, IRR_JOURNAL_KIND_OP_START, payload,
                                    (uint8_t)sizeof(payload)));

    irr_operation_store_t store;
    TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&store));
    TEST_ASSERT_FALSE(store.ready);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_CORRUPT, store.status);
    irr_operation_admission_t request = make_request();
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_ERR_CORRUPT,
        irr_operation_store_admit(&store, &request, 1000, NULL, NULL));
}

static void test_recording_uncertain_result_does_not_clear_recovery(void)
{
    reset_media();
    irr_operation_store_t store;
    TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&store));

    irr_operation_admission_t request = make_request();
    irr_operation_id_t id = IRR_OPERATION_ID_NONE;
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&store, &request, 1000, &id, NULL));
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_OK,
        irr_operation_store_dispatch_intent(&store, id, IRR_OP_PHASE_STARTING,
                                           2000, NULL));

    irr_operation_store_t recovered;
    TEST_ASSERT_EQUAL_UINT32(1u, reopen_store(&recovered));
    TEST_ASSERT_EQUAL_UINT32(1u, irr_operation_store_unreconciled_count(&recovered));

    irr_operation_id_t next = 99u;
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_ERR_STATE,
        irr_operation_store_admit(&recovered, &request, 3000, &next, NULL));
    TEST_ASSERT_EQUAL_UINT64(99u, next);
    TEST_ASSERT_EQUAL_UINT64(2u, recovered.next_id);
    TEST_ASSERT_EQUAL_UINT32(1u, irr_operation_store_active_count(&recovered));

    irr_operation_result_t result =
        make_result(id, IRR_OP_OUTCOME_UNCERTAIN, 4000);
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_OK,
        irr_operation_store_finish(&recovered, &result, NULL));
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_unreconciled_count(&recovered));

    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_ERR_STATE,
        irr_operation_store_admit(&recovered, &request, 5000, &next, NULL));
    TEST_ASSERT_EQUAL_UINT64(99u, next);
}

static void test_recovered_dispatch_cannot_be_reconciled_as_success(void)
{
    reset_media();
    irr_operation_store_t store;
    TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&store));

    irr_operation_admission_t request = make_request();
    irr_operation_id_t id = IRR_OPERATION_ID_NONE;
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&store, &request, 1000, &id, NULL));
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_OK,
        irr_operation_store_dispatch_intent(&store, id, IRR_OP_PHASE_STARTING,
                                           2000, NULL));

    irr_operation_store_t recovered;
    TEST_ASSERT_EQUAL_UINT32(1u, reopen_store(&recovered));
    uint32_t records = recovered.journal.count;

    irr_operation_result_t result =
        make_result(id, IRR_OP_OUTCOME_SUCCESS, 3000);
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_ERR_STATE,
        irr_operation_store_finish(&recovered, &result, NULL));
    TEST_ASSERT_EQUAL_UINT32(records, recovered.journal.count);
    TEST_ASSERT_EQUAL_UINT32(1u, irr_operation_store_active_count(&recovered));
    TEST_ASSERT_EQUAL_UINT32(1u, irr_operation_store_unreconciled_count(&recovered));
    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, id, &entry));
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_RECOVERY_UNCERTAIN_AFTER_DISPATCH, entry.recovery);

    result.outcome = IRR_OP_OUTCOME_UNCERTAIN;
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_OK,
        irr_operation_store_finish(&recovered, &result, NULL));
    TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, id, &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_UNCERTAIN, entry.view.outcome);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_RECOVERY_NONE, entry.recovery);
}

static void test_unknown_volume_sentinels_survive_recovery(void)
{
    reset_media();
    irr_operation_store_t store;
    TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&store));

    irr_operation_admission_t request = make_request();
    irr_operation_id_t id = IRR_OPERATION_ID_NONE;
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&store, &request, 1000, &id, NULL));
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_OK,
        irr_operation_store_dispatch_intent(&store, id, IRR_OP_PHASE_STARTING,
                                           2000, NULL));

    irr_operation_result_t result =
        make_result(id, IRR_OP_OUTCOME_UNCERTAIN, 3000);
    result.common_meter_ul = IRR_OPERATION_VOLUME_UNKNOWN;
    result.estimated_destination_ul = IRR_OPERATION_VOLUME_UNKNOWN;
    result.uncertain_ul = IRR_OPERATION_VOLUME_UNKNOWN;
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_OK,
        irr_operation_store_finish(&store, &result, NULL));

    irr_operation_store_t recovered;
    TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&recovered));
    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, id, &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_UNCERTAIN, entry.view.outcome);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN,
                             entry.view.common_meter_ul);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN,
                             entry.view.estimated_destination_ul);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN,
                             entry.view.uncertain_ul);
}

static void test_recovery_rejects_uncertain_terminal_without_intent(void)
{
    reset_media();
    irr_operation_store_t store;
    TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&store));

    irr_operation_admission_t request = make_request();
    irr_operation_id_t id = IRR_OPERATION_ID_NONE;
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&store, &request, 1000, &id, NULL));
    TEST_ASSERT_EQUAL_UINT64(
        2u, append_raw_terminal(&store.journal, id, IRR_OP_OUTCOME_UNCERTAIN,
                                IRR_OP_REJECT_NONE, 3000));

    irr_operation_store_t recovered;
    TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&recovered));
    TEST_ASSERT_FALSE(recovered.ready);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_CORRUPT, recovered.status);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_active_count(&recovered));
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_ERR_CORRUPT,
        irr_operation_store_admit(&recovered, &request, 4000, NULL, NULL));
}

static void test_recovery_rejects_success_with_rejection(void)
{
    reset_media();
    irr_operation_store_t store;
    TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&store));

    irr_operation_admission_t request = make_request();
    irr_operation_id_t id = IRR_OPERATION_ID_NONE;
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&store, &request, 1000, &id, NULL));
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_OK,
        irr_operation_store_dispatch_intent(&store, id, IRR_OP_PHASE_STARTING,
                                           2000, NULL));
    TEST_ASSERT_EQUAL_UINT64(
        3u, append_raw_terminal(&store.journal, id, IRR_OP_OUTCOME_SUCCESS,
                                IRR_OP_REJECT_INVALID_TARGET, 3000));

    irr_operation_store_t recovered;
    TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&recovered));
    TEST_ASSERT_FALSE(recovered.ready);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_CORRUPT, recovered.status);
}

static void test_close_boundary_and_late_dispatch_are_rejected(void)
{
    reset_media();
    irr_operation_store_t store;
    TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&store));
    irr_operation_admission_t request = make_request();
    request.request.window_close_us = 1000;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_WINDOW,
        irr_operation_store_admit(&store, &request, 1000, NULL, NULL));
    request = make_request();
    irr_operation_id_t id = IRR_OPERATION_ID_NONE;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&store, &request, 1000, &id, NULL));
    uint32_t records = store.journal.count;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_EXPIRED,
        irr_operation_store_dispatch_intent(&store, id, IRR_OP_PHASE_PREPARING,
                                            request.request.expiry_us, NULL));
    TEST_ASSERT_EQUAL_UINT32(records, store.journal.count);
}

static void test_atomic_binding_and_reservation_snapshot_roundtrip(void)
{
    reset_media();
    irr_operation_store_t store;
    TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&store));
    irr_operation_admission_t admission = make_request();
    admission.binding.pc_serial = UINT32_C(0x11223344);
    admission.binding.vc_serial = UINT32_C(0x55667788);
    admission.reserved_ul = 6500u; /* codec evidence, not a tank admission test */
    admission.request.civil_open_epoch_s = 100;
    admission.request.civil_close_epoch_s = 200;
    irr_operation_id_t id = IRR_OPERATION_ID_NONE;
    irr_operation_view_t view;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&store, &admission, 1000, &id, &view));
    TEST_ASSERT_EQUAL_UINT32(1u, store.journal.count);
    TEST_ASSERT_EQUAL_UINT64(6500u, view.reserved_ul);
    uint8_t payload[IRR_JOURNAL_MAX_PAYLOAD], len, kind;
    TEST_ASSERT_EQUAL_UINT32(110u, irr_journal_decode(g_backing, sizeof(g_backing),
        NULL, &kind, payload, &len));
    TEST_ASSERT_EQUAL_UINT8(IRR_JOURNAL_KIND_OP_ADMIT, kind);
    TEST_ASSERT_EQUAL_UINT8(95u, len);
    const uint8_t expected[] = {0x44, 0x33, 0x22, 0x11, 0x88, 0x77, 0x66, 0x55,
        3, 0x64, 0x19, 0, 0, 0, 0, 0, 0};
    TEST_ASSERT_EQUAL_MEMORY(expected, payload + 62u, sizeof(expected));
    admission.binding.pc_serial = 9u;
    admission.binding.physical_outlet = 0u;
    admission.reserved_ul = 0u; /* caller mutation cannot retarget durable work */
    irr_operation_store_t recovered;
    TEST_ASSERT_EQUAL_UINT32(1u, reopen_store(&recovered));
    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, id, &entry));
    TEST_ASSERT_TRUE(entry.binding_known);
    TEST_ASSERT_EQUAL_UINT32(UINT32_C(0x11223344), entry.binding.pc_serial);
    TEST_ASSERT_EQUAL_UINT32(UINT32_C(0x55667788), entry.binding.vc_serial);
    TEST_ASSERT_EQUAL_UINT8(3u, entry.binding.physical_outlet);
    TEST_ASSERT_EQUAL_UINT64(6500u, entry.view.reserved_ul);
    TEST_ASSERT_EQUAL_INT64(100, entry.request.civil_open_epoch_s);
    TEST_ASSERT_EQUAL_INT64(200, entry.request.civil_close_epoch_s);
}

static void test_invalid_binding_and_reservation_never_publish(void)
{
    reset_media();
    irr_operation_store_t store;
    TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&store));
    for (unsigned i = 0; i < 5u; ++i) {
        irr_operation_admission_t admission = make_request();
        switch (i) {
        case 0: admission.binding.pc_serial = 0u; break;
        case 1: admission.binding.vc_serial = admission.binding.pc_serial; break;
        case 2: admission.binding.physical_outlet = 4u; break;
        case 3: admission.reserved_ul = 4999u; break;
        default: admission.reserved_ul = IRR_OPERATION_VOLUME_UNKNOWN; break;
        }
        irr_operation_id_t id = 99u;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_ARGUMENT,
            irr_operation_store_admit(&store, &admission, 1000, &id, NULL));
        TEST_ASSERT_EQUAL_UINT64(99u, id);
        TEST_ASSERT_EQUAL_UINT32(0u, store.journal.count);
        TEST_ASSERT_EQUAL_UINT32(0u, store.active_count);
        TEST_ASSERT_EQUAL_UINT64(1u, store.next_id);
    }
}

static void test_torn_admission_never_publishes_partial_snapshot(void)
{
    for (uint32_t cut = 0; cut < 110u; ++cut) {
        reset_media();
        irr_operation_store_t store;
        TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&store));
        irr_operation_admission_t admission = make_request();
        admission.reserved_ul = 6500u;
        g_media.fault.tear_write_after = cut;
        irr_operation_id_t id = IRR_OPERATION_ID_NONE;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STORAGE,
            irr_operation_store_admit(&store, &admission, 1000, &id, NULL));
        TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_ID_NONE, id);
        TEST_ASSERT_EQUAL_UINT32(0u, store.active_count);
        TEST_ASSERT_FALSE(store.ready);
        irr_operation_store_t recovered;
        uint32_t active = reopen_store(&recovered);
        /* An unwritten suffix may equal erased bytes and still pass the CRC;
         * then recovery must retain the complete evidence, never a partial one. */
        if (active != 0u) {
            TEST_ASSERT_TRUE(recovered.ready);
            TEST_ASSERT_EQUAL_UINT32(1u, active);
            irr_operation_store_entry_t entry;
            TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, 1u, &entry));
            TEST_ASSERT_TRUE(entry.binding_known);
            TEST_ASSERT_EQUAL_UINT32(2u, entry.binding.pc_serial);
            TEST_ASSERT_EQUAL_UINT32(1u, entry.binding.vc_serial);
            TEST_ASSERT_EQUAL_UINT8(3u, entry.binding.physical_outlet);
            TEST_ASSERT_EQUAL_UINT64(6500u, entry.view.reserved_ul);
            TEST_ASSERT_EQUAL_UINT64(2u, recovered.next_id);
        } else if (cut != 0u) {
            TEST_ASSERT_FALSE(recovered.ready);
        }
    }
}

static void put_test_u64(uint8_t *out, uint64_t value)
{
    for (unsigned i = 0; i < 8u; ++i) out[i] = (uint8_t)(value >> (8u * i));
}

static void test_legacy_journal_recovers_without_invented_metadata(void)
{
    reset_media();
    irr_journal_t journal;
    irr_journal_init(&journal, &g_media, 0u, REGION);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_journal_recover(&journal));
    uint8_t payload[62] = {0};
    payload[0] = 1u;
    payload[1] = IRR_OP_TRIGGER_MANUAL;
    put_test_u64(payload + 2, 1u);
    put_test_u64(payload + 10, 1u);
    put_test_u64(payload + 22, 5000u);
    put_test_u64(payload + 38, IRR_TIME_NEVER);
    put_test_u64(payload + 46, 1000000u);
    put_test_u64(payload + 54, 1000u);
    TEST_ASSERT_EQUAL_UINT64(1u, irr_journal_append(&journal, IRR_JOURNAL_KIND_OP_ADMIT,
        payload, (uint8_t)sizeof(payload)));
    irr_operation_store_t recovered;
    TEST_ASSERT_EQUAL_UINT32(1u, reopen_store(&recovered));
    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, 1u, &entry));
    TEST_ASSERT_FALSE(entry.binding_known);
    TEST_ASSERT_EQUAL_UINT32(0u, entry.binding.pc_serial);
    TEST_ASSERT_EQUAL_UINT64(0u, entry.view.reserved_ul);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STATE,
        irr_operation_store_dispatch_intent(&recovered, 1u, IRR_OP_PHASE_OPENING, 2000, NULL));
    irr_operation_result_t cancelled = make_result(1u, IRR_OP_OUTCOME_CANCELLED, 3000);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_finish(&recovered, &cancelled, NULL)); /* v2 after v1 */
    irr_operation_admission_t admission = make_request();
    irr_operation_id_t next = IRR_OPERATION_ID_NONE;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&recovered, &admission, 4000, &next, NULL));
    TEST_ASSERT_EQUAL_UINT64(2u, next);
    irr_operation_store_t mixed;
    TEST_ASSERT_EQUAL_UINT32(1u, reopen_store(&mixed));
    TEST_ASSERT_TRUE(mixed.ready);
    TEST_ASSERT_TRUE(irr_operation_store_get(&mixed, 1u, &entry));
    TEST_ASSERT_FALSE(entry.binding_known);
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_TRUE(irr_operation_store_get(&mixed, 2u, &entry));
    TEST_ASSERT_TRUE(entry.binding_known);
}

static void test_crc_valid_bad_binding_metadata_fences_recovery(void)
{
    reset_media();
    irr_operation_store_t store;
    TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&store));
    irr_operation_admission_t admission = make_request();
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&store, &admission, 1000, NULL, NULL));
    uint8_t original[IRR_JOURNAL_MAX_PAYLOAD], len;
    TEST_ASSERT_EQUAL_UINT32(110u, irr_journal_decode(g_backing, sizeof(g_backing),
        NULL, NULL, original, &len));
    for (unsigned i = 0; i < 8u; ++i) {
        uint8_t payload[sizeof(original)];
        memcpy(payload, original, sizeof(payload));
        uint8_t malformed_len = len;
        switch (i) {
        case 0: payload[62] = 0u; break; /* zero PC */
        case 1: payload[70] = 4u; break;
        case 2: put_test_u64(payload + 71, IRR_OPERATION_VOLUME_UNKNOWN); break;
        case 3: payload[0] = 3u; break; /* unknown schema */
        case 4: malformed_len--; break;
        case 5: payload[66] = 2u; break; /* equal PC/VC identity */
        case 6: put_test_u64(payload + 71, 4999u); break;
        default: put_test_u64(payload + 87, UINT64_MAX); break;
        }
        reset_media();
        irr_journal_t journal;
        irr_journal_init(&journal, &g_media, 0u, REGION);
        (void)irr_journal_recover(&journal);
        TEST_ASSERT_EQUAL_UINT64(1u, irr_journal_append(&journal,
            IRR_JOURNAL_KIND_OP_ADMIT, payload, malformed_len));
        irr_operation_store_t recovered;
        TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&recovered));
        TEST_ASSERT_FALSE(recovered.ready);
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_CORRUPT, recovered.status);
    }
}

static void test_v1_historical_window_and_expiry_rules_remain_recoverable(void)
{
    reset_media();
    irr_journal_t journal;
    irr_journal_init(&journal, &g_media, 0u, REGION);
    (void)irr_journal_recover(&journal);
    uint8_t admit[62] = {0};
    admit[0] = 1u;
    admit[1] = IRR_OP_TRIGGER_SCHEDULED;
    put_test_u64(admit + 2, 1u);
    put_test_u64(admit + 10, 42u);
    put_test_u64(admit + 22, 5000u);
    put_test_u64(admit + 38, 1000u); /* v1 could admit at inclusive close */
    put_test_u64(admit + 46, 2000u);
    put_test_u64(admit + 54, 1000u);
    TEST_ASSERT_EQUAL_UINT64(1u, irr_journal_append(&journal,
        IRR_JOURNAL_KIND_OP_ADMIT, admit, (uint8_t)sizeof(admit)));
    uint8_t dispatch[18] = {0};
    dispatch[0] = 1u;
    dispatch[9] = IRR_OP_PHASE_OPENING;
    put_test_u64(dispatch + 1, 1u);
    put_test_u64(dispatch + 10, 3000u); /* v1 did not check expiry before intent */
    TEST_ASSERT_EQUAL_UINT64(2u, irr_journal_append(&journal,
        IRR_JOURNAL_KIND_OP_DISPATCH_INTENT, dispatch, (uint8_t)sizeof(dispatch)));
    uint8_t terminal[44] = {0};
    terminal[0] = 1u;
    put_test_u64(terminal + 1, 1u);
    terminal[9] = IRR_OP_OUTCOME_FAILED;
    terminal[11] = IRR_ISOLATION_ELECTRICAL;
    put_test_u64(terminal + 36, 4000u);
    TEST_ASSERT_EQUAL_UINT64(3u, irr_journal_append(&journal,
        IRR_JOURNAL_KIND_OP_TERMINAL, terminal, (uint8_t)sizeof(terminal)));
    irr_operation_store_t recovered;
    TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&recovered));
    TEST_ASSERT_TRUE(recovered.ready);
    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, 1u, &entry));
    TEST_ASSERT_FALSE(entry.binding_known);
    TEST_ASSERT_TRUE(entry.dispatch_intent);
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_FAILED, entry.view.outcome);
    TEST_ASSERT_EQUAL_UINT64(2u, recovered.next_id);
}

static void test_v2_admission_rejects_legacy_dispatch_downgrade(void)
{
    reset_media();
    irr_operation_store_t store;
    TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&store));
    irr_operation_admission_t admission = make_request();
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&store, &admission, 1000, NULL, NULL));
    uint8_t dispatch[18] = {0};
    dispatch[0] = 1u;
    put_test_u64(dispatch + 1, 1u);
    dispatch[9] = IRR_OP_PHASE_OPENING;
    put_test_u64(dispatch + 10, 2000000u);
    TEST_ASSERT_EQUAL_UINT64(2u, irr_journal_append(&store.journal,
        IRR_JOURNAL_KIND_OP_DISPATCH_INTENT, dispatch, sizeof(dispatch)));
    irr_operation_store_t recovered;
    TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&recovered));
    TEST_ASSERT_FALSE(recovered.ready);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_CORRUPT, recovered.status);
}

static void test_terminal_recovery_classification_and_destination_unknown(void)
{
    for (unsigned variant = 0; variant < 10u; ++variant) {
        reset_media();
        irr_operation_store_t store;
        TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&store));
        irr_operation_admission_t admission = make_request();
        irr_operation_id_t id = IRR_OPERATION_ID_NONE;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_admit(&store, &admission, 1000, &id, NULL));
        bool dispatched = variant != 6u && variant != 7u;
        if (dispatched)
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
                irr_operation_store_dispatch_intent(&store, id, IRR_OP_PHASE_OPENING, 2000, NULL));
        irr_operation_result_t result = make_result(id, IRR_OP_OUTCOME_SUCCESS, 3000);
        bool required = true;
        switch (variant) {
        case 0: result.outcome = IRR_OP_OUTCOME_UNCERTAIN; break;
        case 1: result.outcome = IRR_OP_OUTCOME_FAILED;
                result.common_meter_ul = IRR_OPERATION_VOLUME_UNKNOWN; break;
        case 2: result.uncertain_ul = IRR_OPERATION_VOLUME_UNKNOWN; break;
        case 3: result.isolation_quality = IRR_ISOLATION_NONE; break;
        case 4: result.estimated_destination_ul = IRR_OPERATION_VOLUME_UNKNOWN;
                required = false; break;
        case 5: result.uncertain_ul = 200u; required = false; break;
        case 6: result.outcome = IRR_OP_OUTCOME_CANCELLED;
                result.common_meter_ul = 0u;
                result.estimated_destination_ul = 0u;
                result.isolation_quality = IRR_ISOLATION_NONE;
                required = false; break;
        case 7: result.outcome = IRR_OP_OUTCOME_FAILED;
                result.common_meter_ul = IRR_OPERATION_VOLUME_UNKNOWN; break;
        case 8: result.outcome = IRR_OP_OUTCOME_FAILED; required = false; break;
        default: result.outcome = IRR_OP_OUTCOME_CANCELLED; required = false; break;
        }
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_finish(&store, &result, NULL));
        TEST_ASSERT_TRUE(store.ready);
        TEST_ASSERT_EQUAL_INT(required, irr_operation_store_recovery_required(&store));
        irr_operation_store_entry_t entry;
        TEST_ASSERT_TRUE(irr_operation_store_get(&store, id, &entry));
        TEST_ASSERT_EQUAL_INT(required, entry.recovery_required);
        irr_operation_store_t recovered;
        TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&recovered));
        TEST_ASSERT_TRUE(recovered.ready);
        TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_unreconciled_count(&recovered));
        TEST_ASSERT_EQUAL_INT(required, irr_operation_store_recovery_required(&recovered));
        TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, id, &entry));
        TEST_ASSERT_EQUAL_INT(required, entry.recovery_required);
    }
    TEST_ASSERT_TRUE(irr_operation_store_recovery_required(NULL));
    irr_operation_store_t unready;
    irr_operation_store_init(&unready, &g_media, 0u, REGION);
    TEST_ASSERT_TRUE(irr_operation_store_recovery_required(&unready));
}

static void test_recovery_gate_blocks_repeat_intent_but_allows_safety_results(void)
{
    reset_media();
    irr_operation_store_t store;
    TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&store));
    irr_operation_admission_t admission = make_request();
    irr_operation_id_t ids[2];
    for (unsigned i = 0; i < 2u; ++i) {
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_admit(&store, &admission, 1000, &ids[i], NULL));
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_dispatch_intent(&store, ids[i], IRR_OP_PHASE_OPENING, 2000, NULL));
    }
    irr_operation_result_t result = make_result(ids[0], IRR_OP_OUTCOME_UNCERTAIN, 3000);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_finish(&store, &result, NULL));
    uint32_t records = store.journal.count;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STATE,
        irr_operation_store_dispatch_intent(&store, ids[1], IRR_OP_PHASE_STARTING, 4000, NULL));
    TEST_ASSERT_EQUAL_UINT32(records, store.journal.count);
    result = make_result(ids[1], IRR_OP_OUTCOME_FAILED, 5000);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_finish(&store, &result, NULL));
    TEST_ASSERT_EQUAL_UINT32(0u, store.active_count);
    TEST_ASSERT_TRUE(store.ready);
    TEST_ASSERT_TRUE(irr_operation_store_recovery_required(&store));
    irr_operation_store_t recovered;
    TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&recovered));
    TEST_ASSERT_TRUE(irr_operation_store_recovery_required(&recovered));
}

static void test_uncertainty_survives_eviction_in_historical_journal(void)
{
    for (unsigned variant = 0; variant < 5u; ++variant) {
        reset_media();
        irr_operation_store_t store;
        TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&store));
        irr_operation_admission_t admission = make_request();
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_admit(&store, &admission, 1000, NULL, NULL));
        uint8_t admit[IRR_JOURNAL_MAX_PAYLOAD], len;
        TEST_ASSERT_EQUAL_UINT32(110u, irr_journal_decode(g_backing, sizeof(g_backing),
            NULL, NULL, admit, &len));
        if (variant >= 3u) {
            /* Construct old-format facts, not an authorized recovery/erase path. */
            reset_media();
            irr_journal_init(&store.journal, &g_media, 0u, REGION);
            (void)irr_journal_recover(&store.journal);
            admit[0] = variant == 3u ? 1u : IRR_OPERATION_STORE_SCHEMA_VERSION;
            if (variant == 3u) len = 62u;
            TEST_ASSERT_NOT_EQUAL_UINT64(0u, irr_journal_append(&store.journal,
                IRR_JOURNAL_KIND_OP_ADMIT, admit, len));
            uint8_t dispatch[18] = {0};
            dispatch[0] = admit[0];
            put_test_u64(dispatch + 1, 1u);
            dispatch[9] = IRR_OP_PHASE_OPENING;
            put_test_u64(dispatch + 10, 2000u);
            TEST_ASSERT_NOT_EQUAL_UINT64(0u, irr_journal_append(&store.journal,
                IRR_JOURNAL_KIND_OP_DISPATCH_INTENT, dispatch, sizeof(dispatch)));
            uint8_t terminal[44] = {0};
            terminal[0] = admit[0];
            put_test_u64(terminal + 1, 1u);
            terminal[9] = IRR_OP_OUTCOME_FAILED;
            terminal[11] = IRR_ISOLATION_MECHANICAL;
            put_test_u64(terminal + 36, 3000u);
            TEST_ASSERT_NOT_EQUAL_UINT64(0u, irr_journal_append(&store.journal,
                IRR_JOURNAL_KIND_OP_TERMINAL, terminal, sizeof(terminal)));
        } else {
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
                irr_operation_store_dispatch_intent(&store, 1u, IRR_OP_PHASE_OPENING, 2000, NULL));
            if (variant != 0u) TEST_ASSERT_EQUAL_UINT32(1u, reopen_store(&store));
            irr_operation_result_t result = make_result(1u, variant == 0u ? IRR_OP_OUTCOME_UNCERTAIN :
                variant == 1u ? IRR_OP_OUTCOME_FAILED : IRR_OP_OUTCOME_CANCELLED, 3000);
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
                irr_operation_store_finish(&store, &result, NULL));
        }
        /* Historical facts may outlive the recent result slots. Append them
         * directly; the live admission gate must remain blocked throughout. */
        for (uint64_t id = 2u; id <= IRR_OPERATION_STORE_SLOTS + 2u; ++id) {
            put_test_u64(admit + 2, id);
            put_test_u64(admit + 54, 4000u + id * 100u);
            TEST_ASSERT_NOT_EQUAL_UINT64(0u, irr_journal_append(&store.journal,
                IRR_JOURNAL_KIND_OP_ADMIT, admit, len));
            uint8_t terminal[44] = {0};
            terminal[0] = admit[0];
            put_test_u64(terminal + 1, id);
            terminal[9] = IRR_OP_OUTCOME_CANCELLED;
            put_test_u64(terminal + 36, 5000u + id * 100u);
            TEST_ASSERT_NOT_EQUAL_UINT64(0u, irr_journal_append(&store.journal,
                IRR_JOURNAL_KIND_OP_TERMINAL, terminal, sizeof(terminal)));
        }
        for (unsigned boot = 0; boot < 2u; ++boot) {
            irr_operation_store_t recovered;
            TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&recovered));
            TEST_ASSERT_TRUE(recovered.ready);
            irr_operation_store_entry_t old;
            TEST_ASSERT_FALSE(irr_operation_store_get(&recovered, 1u, &old));
            TEST_ASSERT_TRUE(irr_operation_store_recovery_required(&recovered));
            uint32_t count = recovered.journal.count;
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STATE,
                irr_operation_store_admit(&recovered, &admission, 10000, NULL, NULL));
            TEST_ASSERT_EQUAL_UINT32(count, recovered.journal.count);
        }
    }
}

static void test_known_failed_recovery_does_not_clear_the_gate(void)
{
    for (unsigned cancelled = 0; cancelled < 2u; ++cancelled) {
        reset_media();
        irr_operation_store_t first;
        TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&first));
        irr_operation_admission_t admission = make_request();
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_admit(&first, &admission, 1000, NULL, NULL));
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_dispatch_intent(&first, 1u, IRR_OP_PHASE_OPENING, 2000, NULL));
        irr_operation_store_t recovered;
        TEST_ASSERT_EQUAL_UINT32(1u, reopen_store(&recovered));
        irr_operation_result_t result = make_result(1u,
            cancelled ? IRR_OP_OUTCOME_CANCELLED : IRR_OP_OUTCOME_FAILED, 3000);
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_finish(&recovered, &result, NULL));
        uint8_t terminal[IRR_JOURNAL_MAX_PAYLOAD], len;
        TEST_ASSERT_EQUAL_UINT32(60u, irr_journal_decode(g_backing + recovered.journal.head - 60u,
            60u, NULL, NULL, terminal, &len));
        TEST_ASSERT_EQUAL_UINT8(45u, len);
        TEST_ASSERT_EQUAL_UINT8(IRR_OPERATION_STORE_TERMINAL_VERSION, terminal[0]);
        TEST_ASSERT_EQUAL_UINT8(1u, terminal[44]); /* unclean result cannot clear recovery */
        TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_unreconciled_count(&recovered));
        TEST_ASSERT_TRUE(irr_operation_store_recovery_required(&recovered));
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STATE,
            irr_operation_store_admit(&recovered, &admission, 4000, NULL, NULL));
        irr_operation_store_t later;
        TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&later));
        TEST_ASSERT_TRUE(later.ready);
        TEST_ASSERT_TRUE(irr_operation_store_recovery_required(&later));
    }
}

static void test_terminal_recovery_marker_validation_and_legacy_conservatism(void)
{
    for (unsigned variant = 0; variant < 8u; ++variant) {
        reset_media();
        irr_operation_store_t store;
        TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&store));
        irr_operation_admission_t admission = make_request();
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_admit(&store, &admission, 1000, NULL, NULL));
        if (variant != 4u)
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
                irr_operation_store_dispatch_intent(&store, 1u, IRR_OP_PHASE_OPENING, 2000, NULL));
        uint8_t terminal[45] = {0};
        terminal[0] = IRR_OPERATION_STORE_TERMINAL_VERSION;
        put_test_u64(terminal + 1, 1u);
        terminal[9] = variant == 3u ? IRR_OP_OUTCOME_SUCCESS : IRR_OP_OUTCOME_CANCELLED;
        terminal[11] = IRR_ISOLATION_ELECTRICAL;
        put_test_u64(terminal + 12, 4000u);
        put_test_u64(terminal + 20, 3500u);
        put_test_u64(terminal + 36, 3000u);
        terminal[44] = variant == 0u ? 0u : variant == 2u ? 2u : 1u;
        uint8_t len = sizeof(terminal);
        if (variant == 5u || variant == 7u) len--;
        if (variant == 6u || variant == 7u) terminal[0] = IRR_OPERATION_STORE_SCHEMA_VERSION;
        TEST_ASSERT_NOT_EQUAL_UINT64(0u, irr_journal_append(&store.journal,
            IRR_JOURNAL_KIND_OP_TERMINAL, terminal, len));
        irr_operation_store_t recovered;
        TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&recovered));
        bool valid = variant <= 1u || variant == 7u;
        TEST_ASSERT_EQUAL_INT(valid, recovered.ready);
        TEST_ASSERT_EQUAL_INT(variant != 0u, irr_operation_store_recovery_required(&recovered));
    }
}

static void test_ambiguous_terminal_writes_never_publish_or_lose_recovery_evidence(void)
{
    for (unsigned marked = 0; marked < 2u; ++marked) {
        for (unsigned failure = 0; failure < 62u; ++failure) {
            reset_media();
            irr_operation_store_t store;
            TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&store));
            irr_operation_admission_t admission = make_request();
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
                irr_operation_store_admit(&store, &admission, 1000, NULL, NULL));
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
                irr_operation_store_dispatch_intent(&store, 1u, IRR_OP_PHASE_OPENING, 2000, NULL));
            if (marked != 0u) TEST_ASSERT_EQUAL_UINT32(1u, reopen_store(&store));
            if (failure < 60u) g_media.fault.tear_write_after = failure;
            else if (failure == 60u) g_media.fault.fail_sync = true;
            else g_media.fault.fail_read_off = store.journal.head;
            irr_operation_result_t result = make_result(1u, IRR_OP_OUTCOME_FAILED, 3000);
            irr_operation_view_t view, before;
            memset(&view, 0xA5, sizeof(view));
            before = view;
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STORAGE,
                irr_operation_store_finish(&store, &result, &view));
            TEST_ASSERT_EQUAL_MEMORY(&before, &view, sizeof(view));
            TEST_ASSERT_FALSE(store.ready);
            TEST_ASSERT_TRUE(irr_operation_store_recovery_required(&store));
            irr_operation_store_entry_t entry;
            TEST_ASSERT_TRUE(irr_operation_store_get(&store, 1u, &entry));
            TEST_ASSERT_FALSE(entry.terminal_committed);
            irr_fault_reset(&g_media.fault);
            irr_operation_store_t recovered;
            (void)reopen_store(&recovered);
            if (recovered.ready && irr_operation_store_get(&recovered, 1u, &entry) &&
                entry.terminal_committed) {
                TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_FAILED, entry.view.outcome);
                TEST_ASSERT_EQUAL_INT(marked != 0u,
                    irr_operation_store_recovery_required(&recovered));
            } else {
                TEST_ASSERT_TRUE(irr_operation_store_recovery_required(&recovered));
            }
            if (failure >= 60u) {
                TEST_ASSERT_TRUE(recovered.ready);
                TEST_ASSERT_TRUE(entry.terminal_committed);
            }
        }
    }
}

static const irr_operation_store_identity_t identity_a =
    {{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16}};

static void recover_with_identity(irr_operation_store_t *store,
                                   const irr_operation_store_identity_t *identity)
{
    irr_operation_store_init(store, &g_media, 0u, REGION);
    TEST_ASSERT_TRUE(irr_operation_store_require_identity(store, identity));
    (void)irr_operation_store_recover(store);
}

static void test_required_identity_rejects_empty_erased_and_substituted_media(void)
{
    reset_media();
    irr_operation_store_t store;
    recover_with_identity(&store, &identity_a);
    TEST_ASSERT_FALSE(store.ready);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_IDENTITY, store.status);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_provision_empty(&g_media, 0u, REGION, &identity_a));
    recover_with_identity(&store, &identity_a);
    TEST_ASSERT_TRUE(store.ready);
    TEST_ASSERT_TRUE(store.identity_seen);
    TEST_ASSERT_EQUAL_UINT32(1u, store.journal.count);
    TEST_ASSERT_EQUAL_UINT64(1u, store.next_id);
    irr_operation_admission_t request = make_request();
    irr_operation_id_t id = 0u;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&store, &request, 1000, &id, NULL));
    TEST_ASSERT_EQUAL_UINT64(1u, id); /* marker sequence is not an operation ID */
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_dispatch_intent(&store, id, IRR_OP_PHASE_OPENING, 2000, NULL));
    irr_operation_result_t uncertain = make_result(id, IRR_OP_OUTCOME_UNCERTAIN, 3000);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_finish(&store, &uncertain, NULL));
    recover_with_identity(&store, &identity_a);
    TEST_ASSERT_TRUE(store.ready);
    TEST_ASSERT_TRUE(irr_operation_store_recovery_required(&store));
    /* Synthetic loss, not an authorized clearing/provisioning procedure. */
    memset(g_backing, 0xFF, sizeof(g_backing));
    recover_with_identity(&store, &identity_a);
    TEST_ASSERT_FALSE(store.ready);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_IDENTITY, store.status);
    TEST_ASSERT_TRUE(irr_operation_store_recovery_required(&store));

    irr_operation_store_identity_t other = identity_a;
    other.bytes[0] ^= 0x40u;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_provision_empty(&g_media, 0u, REGION, &other));
    uint8_t before[REGION];
    memcpy(before, g_backing, sizeof(before));
    recover_with_identity(&store, &identity_a);
    TEST_ASSERT_FALSE(store.ready);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_IDENTITY, store.status);
    TEST_ASSERT_EQUAL_MEMORY(before, g_backing, sizeof(before));
}

static void test_identity_provisioning_never_overwrites_existing_evidence(void)
{
    reset_media();
    irr_operation_store_identity_t invalid = {{0}};
    TEST_ASSERT_FALSE(irr_operation_store_identity_valid(NULL));
    TEST_ASSERT_FALSE(irr_operation_store_identity_valid(&invalid));
    memset(invalid.bytes, 0xFF, sizeof(invalid.bytes));
    TEST_ASSERT_FALSE(irr_operation_store_identity_valid(&invalid));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_ARGUMENT,
        irr_operation_store_provision_empty(&g_media, 0u, REGION, &invalid));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_FULL,
        irr_operation_store_provision_empty(&g_media, 0u, 31u, &identity_a));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_provision_empty(&g_media, 0u, REGION, &identity_a));
    uint8_t before[REGION];
    memcpy(before, g_backing, sizeof(before));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STATE,
        irr_operation_store_provision_empty(&g_media, 0u, REGION, &identity_a));
    TEST_ASSERT_EQUAL_MEMORY(before, g_backing, sizeof(before));
    reset_media();
    g_backing[100] = 0u; /* dirty tail cannot be silently formatted */
    memcpy(before, g_backing, sizeof(before));
    TEST_ASSERT_NOT_EQUAL(IRR_OPERATION_STORE_OK,
        irr_operation_store_provision_empty(&g_media, 0u, REGION, &identity_a));
    TEST_ASSERT_EQUAL_MEMORY(before, g_backing, sizeof(before));
}

static void test_identity_marker_order_version_and_shape_are_strict(void)
{
    for (unsigned variant = 0; variant < 7u; ++variant) {
        reset_media();
        irr_journal_t journal;
        irr_journal_init(&journal, &g_media, 0u, REGION);
        (void)irr_journal_recover(&journal);
        uint8_t marker[17] = {1u};
        memcpy(marker + 1, identity_a.bytes, sizeof(identity_a.bytes));
        uint8_t len = sizeof(marker);
        if (variant == 0u) marker[0] = 2u;
        if (variant == 1u) len--;
        if (variant == 2u) memset(marker + 1, 0, 16u);
        if (variant == 3u) memset(marker + 1, 0xFF, 16u);
        if (variant == 4u) marker[1] ^= 0x40u;
        if (variant == 6u) {
            uint8_t dummy = 0u;
            TEST_ASSERT_NOT_EQUAL_UINT64(0u, irr_journal_append(&journal,
                IRR_JOURNAL_KIND_OP_START, &dummy, sizeof(dummy)));
        }
        TEST_ASSERT_NOT_EQUAL_UINT64(0u, irr_journal_append(&journal,
            IRR_JOURNAL_KIND_OP_IDENTITY, marker, len));
        if (variant == 5u)
            TEST_ASSERT_NOT_EQUAL_UINT64(0u, irr_journal_append(&journal,
                IRR_JOURNAL_KIND_OP_IDENTITY, marker, len));
        uint8_t before[REGION];
        memcpy(before, g_backing, sizeof(before));
        irr_operation_store_t store;
        recover_with_identity(&store, &identity_a);
        TEST_ASSERT_FALSE(store.ready);
        TEST_ASSERT_TRUE(irr_operation_store_recovery_required(&store));
        TEST_ASSERT_EQUAL_MEMORY(before, g_backing, sizeof(before));
    }
}

static void test_required_identity_cannot_be_adopted_from_bare_recovery(void)
{
    reset_media();
    irr_operation_store_t bare;
    TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&bare));
    TEST_ASSERT_TRUE(bare.ready); /* diagnostic-only behavior */
    irr_operation_admission_t request = make_request();
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&bare, &request, 1000, NULL, NULL));
    irr_operation_store_t required;
    recover_with_identity(&required, &identity_a);
    TEST_ASSERT_FALSE(required.ready);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_IDENTITY, required.status);
    TEST_ASSERT_FALSE(irr_operation_store_require_identity(&bare, &identity_a));
    TEST_ASSERT_FALSE(bare.ready);
    TEST_ASSERT_TRUE(irr_operation_store_recovery_required(&bare));
}

typedef struct {
    irr_media_t *inner;
    unsigned syncs;
    bool written;
    bool fail_sync;
    bool fail_readback;
} identity_fault_context_t;

static int identity_read(void *ctx, uint32_t off, uint8_t *dst, uint32_t len)
{
    identity_fault_context_t *c = ctx;
    if (c->written && c->fail_readback) return IRR_MEDIA_ERR_FAULT;
    return irr_media_read(c->inner, off, dst, len);
}
static int identity_write(void *ctx, uint32_t off, const uint8_t *src, uint32_t len)
{
    identity_fault_context_t *c = ctx;
    c->written = true;
    return irr_media_write(c->inner, off, src, len);
}
static int identity_erase(void *ctx, uint32_t off, uint32_t len)
{
    return irr_media_erase(((identity_fault_context_t *)ctx)->inner, off, len);
}
static int identity_sync(void *ctx)
{
    identity_fault_context_t *c = ctx;
    if (++c->syncs == 2u && c->fail_sync) return IRR_MEDIA_ERR_FAULT;
    return irr_media_sync(c->inner);
}

static void test_ambiguous_identity_provisioning_requires_verification_not_reformat(void)
{
    const irr_media_ops_t ops = {identity_read, identity_write, identity_erase, identity_sync};
    for (unsigned fault = 0; fault < 34u; ++fault) {
        reset_media();
        identity_fault_context_t ctx = {&g_media, 0u, false, fault == 32u, fault == 33u};
        irr_media_t backend;
        TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK,
            irr_media_init_backend(&backend, IRR_MEDIA_FRAM, &ops, &ctx, REGION, 1u));
        if (fault < 32u) g_media.fault.tear_write_after = fault;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STORAGE,
            irr_operation_store_provision_empty(&backend, 0u, REGION, &identity_a));
        irr_fault_reset(&g_media.fault);
        irr_operation_store_t recovered;
        recover_with_identity(&recovered, &identity_a);
        if (recovered.ready) {
            TEST_ASSERT_TRUE(recovered.identity_seen);
            TEST_ASSERT_EQUAL_UINT32(1u, recovered.journal.count);
            TEST_ASSERT_EQUAL_UINT64(1u, recovered.next_id);
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STATE,
                irr_operation_store_provision_empty(&g_media, 0u, REGION, &identity_a));
        } else {
            TEST_ASSERT_TRUE(irr_operation_store_recovery_required(&recovered));
        }
        if (fault >= 32u) TEST_ASSERT_TRUE(recovered.ready); /* complete, ambiguous marker */
    }
}

static void test_identity_provisioning_respects_subregion_bounds(void)
{
    reset_media();
    g_backing[0] = 0x5Au;
    g_backing[REGION - 1u] = 0xA5u;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_ARGUMENT,
        irr_operation_store_provision_empty(&g_media, UINT32_MAX, 64u, &identity_a));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_ARGUMENT,
        irr_operation_store_provision_empty(&g_media, 64u, UINT32_MAX, &identity_a));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_provision_empty(&g_media, 64u, 128u, &identity_a));
    TEST_ASSERT_EQUAL_HEX8(0x5Au, g_backing[0]);
    TEST_ASSERT_EQUAL_HEX8(0xA5u, g_backing[REGION - 1u]);
    for (unsigned i = 1u; i < 64u; ++i) TEST_ASSERT_EQUAL_HEX8(0xFFu, g_backing[i]);
    for (unsigned i = 192u; i < REGION - 1u; ++i) TEST_ASSERT_EQUAL_HEX8(0xFFu, g_backing[i]);
    irr_operation_store_t store;
    irr_operation_store_init(&store, &g_media, 64u, 128u);
    TEST_ASSERT_TRUE(irr_operation_store_require_identity(&store, &identity_a));
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&store));
    TEST_ASSERT_TRUE(store.ready);
}

static void recover_guarded(irr_operation_store_t *store)
{
    irr_operation_store_init(store, &g_media, 0u, REGION);
    TEST_ASSERT_TRUE(irr_operation_store_require_identity(store, &identity_a));
    TEST_ASSERT_TRUE(irr_operation_store_require_run_guard(store));
    (void)irr_operation_store_recover(store);
}

static void provision_guard_fixture(void)
{
    reset_media();
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_provision_empty(&g_media, 0u, REGION, &identity_a));
}

static void test_run_guard_is_a_durable_barrier_not_an_operation_id(void)
{
    provision_guard_fixture();
    irr_operation_store_t store;
    recover_guarded(&store);
    TEST_ASSERT_TRUE(store.ready);
    TEST_ASSERT_TRUE(irr_operation_store_control_suspended(&store));
    irr_operation_admission_t admission = make_request();
    irr_operation_id_t id = 99u;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_SUSPENDED,
        irr_operation_store_admit(&store, &admission, 1000, &id, NULL));
    TEST_ASSERT_EQUAL_UINT64(99u, id);
    uint64_t run = 0u;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_open_run_guard(&store, 1000, &run));
    TEST_ASSERT_EQUAL_UINT64(2u, run);
    TEST_ASSERT_FALSE(irr_operation_store_control_suspended(&store));
    TEST_ASSERT_EQUAL_UINT32(2u, store.journal.count);
    uint8_t payload[IRR_JOURNAL_MAX_PAYLOAD], len, kind;
    uint64_t seq;
    TEST_ASSERT_EQUAL_UINT32(32u, irr_journal_decode(g_backing + 32u, 32u,
        &seq, &kind, payload, &len));
    TEST_ASSERT_EQUAL_UINT8(IRR_JOURNAL_KIND_BOOT_RUN_GUARD, kind);
    TEST_ASSERT_EQUAL_UINT8(17u, len);
    TEST_ASSERT_EQUAL_UINT64(run, seq);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&store, &admission, 1000, &id, NULL));
    TEST_ASSERT_EQUAL_UINT64(1u, id);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_dispatch_intent(&store, id, IRR_OP_PHASE_OPENING, 2000, NULL));
    irr_operation_store_t cold;
    recover_guarded(&cold);
    TEST_ASSERT_TRUE(cold.ready);
    TEST_ASSERT_TRUE(irr_operation_store_control_suspended(&cold));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_SUSPENDED,
        irr_operation_store_dispatch_intent(&cold, id, IRR_OP_PHASE_OPENING, 3000, NULL));
    irr_operation_result_t result = make_result(id, IRR_OP_OUTCOME_UNCERTAIN, 3000);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_finish(&cold, &result, NULL)); /* safety result is not gated */
    run = 99u;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_SUSPENDED,
        irr_operation_store_open_run_guard(&cold, 4000, &run));
    TEST_ASSERT_EQUAL_UINT64(99u, run);
}

static void test_run_revocation_needs_no_new_io_and_survives_recovery(void)
{
    provision_guard_fixture();
    irr_operation_store_t store;
    recover_guarded(&store);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_open_run_guard(&store, 0, NULL));
    irr_operation_admission_t admission = make_request();
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&store, &admission, 1000, NULL, NULL));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_dispatch_intent(&store, 1u, IRR_OP_PHASE_OPENING, 2000, NULL));
    irr_operation_result_t result = make_result(1u, IRR_OP_OUTCOME_SUCCESS, 3000);
    result.common_meter_ul = admission.request.requested_volume_ul;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_finish(&store, &result, NULL));
    uint32_t records = store.journal.count;
    g_media.fault.fail_sync = true;
    irr_operation_store_suspend_run(&store);
    TEST_ASSERT_TRUE(g_media.fault.fail_sync); /* revocation performed no sync */
    TEST_ASSERT_EQUAL_UINT32(records, store.journal.count);
    TEST_ASSERT_TRUE(irr_operation_store_control_suspended(&store));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_SUSPENDED,
        irr_operation_store_admit(&store, &admission, 4000, NULL, NULL));
    irr_fault_reset(&g_media.fault);
    recover_guarded(&store);
    TEST_ASSERT_TRUE(store.ready);
    TEST_ASSERT_FALSE(irr_operation_store_recovery_required(&store));
    TEST_ASSERT_TRUE(irr_operation_store_control_suspended(&store));
    TEST_ASSERT_EQUAL_UINT64(2u, store.run_guard_id);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_SUSPENDED,
        irr_operation_store_open_run_guard(&store, 5000, NULL));
}

static void test_guard_cannot_retroactively_authorize_unsealed_history(void)
{
    provision_guard_fixture();
    irr_operation_store_t bare;
    TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&bare));
    irr_operation_admission_t admission = make_request();
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&bare, &admission, 1000, NULL, NULL));
    irr_operation_store_t required;
    recover_guarded(&required);
    TEST_ASSERT_TRUE(required.ready); /* readable facts, not current permission */
    TEST_ASSERT_EQUAL_UINT64(0u, required.run_guard_id);
    TEST_ASSERT_TRUE(irr_operation_store_control_suspended(&required));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_SUSPENDED,
        irr_operation_store_open_run_guard(&required, 2000, NULL));
}

static void test_guard_record_order_identity_and_time_are_validated(void)
{
    for (unsigned variant = 0; variant < 7u; ++variant) {
        provision_guard_fixture();
        irr_journal_t journal;
        irr_journal_init(&journal, &g_media, 0u, REGION);
        (void)irr_journal_recover(&journal);
        if (variant == 5u) {
            irr_operation_store_t bare;
            (void)reopen_store(&bare);
            irr_operation_admission_t admission = make_request();
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
                irr_operation_store_admit(&bare, &admission, 1000, NULL, NULL));
            journal = bare.journal;
        }
        if (variant == 6u) {
            reset_media(); /* malformed fixture without any identity marker */
            irr_journal_init(&journal, &g_media, 0u, REGION);
            (void)irr_journal_recover(&journal);
        }
        uint8_t guard[17] = {1u};
        put_test_u64(guard + 1, journal.next_seq);
        put_test_u64(guard + 9, 2000u);
        uint8_t len = sizeof(guard);
        if (variant == 0u) guard[0] = 2u;
        if (variant == 1u) len--;
        if (variant == 2u) put_test_u64(guard + 1, journal.next_seq + 1u);
        if (variant == 3u) put_test_u64(guard + 9, IRR_TIME_NEVER);
        TEST_ASSERT_NOT_EQUAL_UINT64(0u, irr_journal_append(&journal,
            IRR_JOURNAL_KIND_BOOT_RUN_GUARD, guard, len));
        if (variant == 4u) {
            put_test_u64(guard + 1, journal.next_seq);
            TEST_ASSERT_NOT_EQUAL_UINT64(0u, irr_journal_append(&journal,
                IRR_JOURNAL_KIND_BOOT_RUN_GUARD, guard, len));
        }
        irr_operation_store_t required;
        recover_guarded(&required);
        TEST_ASSERT_FALSE(required.ready);
        TEST_ASSERT_TRUE(irr_operation_store_control_suspended(&required));
    }
}

static void test_guard_write_failure_never_publishes_owner_claim(void)
{
    const irr_media_ops_t ops = {identity_read, identity_write, identity_erase, identity_sync};
    for (unsigned failure = 0; failure < 35u; ++failure) {
        provision_guard_fixture();
        identity_fault_context_t ctx = {&g_media, 0u, false, failure == 32u, failure == 33u};
        irr_media_t backend;
        TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK,
            irr_media_init_backend(&backend, IRR_MEDIA_FRAM, &ops, &ctx, REGION, 1u));
        irr_operation_store_t store;
        irr_operation_store_init(&store, &backend, 0u, REGION);
        TEST_ASSERT_TRUE(irr_operation_store_require_identity(&store, &identity_a));
        TEST_ASSERT_TRUE(irr_operation_store_require_run_guard(&store));
        (void)irr_operation_store_recover(&store);
        TEST_ASSERT_TRUE(store.ready);
        if (failure < 32u) g_media.fault.tear_write_after = failure;
        if (failure == 34u) g_media.fault.fail_erase_off = store.journal.head;
        uint64_t run = 99u;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STORAGE,
            irr_operation_store_open_run_guard(&store, 1000, &run));
        TEST_ASSERT_EQUAL_UINT64(99u, run);
        TEST_ASSERT_FALSE(store.run_guard_owned);
        TEST_ASSERT_FALSE(store.ready);
        irr_fault_reset(&g_media.fault);
        irr_operation_store_t cold;
        recover_guarded(&cold);
        TEST_ASSERT_TRUE(irr_operation_store_control_suspended(&cold));
        if (failure == 32u || failure == 33u) {
            TEST_ASSERT_TRUE(cold.ready);
            TEST_ASSERT_EQUAL_UINT64(2u, cold.run_guard_id);
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_SUSPENDED,
                irr_operation_store_open_run_guard(&cold, 2000, NULL));
        }
    }
}

static void test_public_recovery_preserves_preclaim_abort_latch(void)
{
    provision_guard_fixture();
    irr_operation_store_t store;
    recover_guarded(&store);
    irr_operation_store_suspend_run(&store);
    TEST_ASSERT_TRUE(store.run_guard_revoked);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&store));
    TEST_ASSERT_TRUE(store.ready);
    TEST_ASSERT_TRUE(store.run_guard_revoked);
    TEST_ASSERT_TRUE(irr_operation_store_control_suspended(&store));
    uint64_t token = 99u;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_SUSPENDED,
        irr_operation_store_open_run_guard(&store, 1000, &token));
    TEST_ASSERT_EQUAL_UINT64(99u, token);
    TEST_ASSERT_EQUAL_UINT32(1u, store.journal.count);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_recovery_is_required_before_admission);
    RUN_TEST(test_admit_durably_allocates_ids_and_recovers);
    RUN_TEST(test_admit_rejects_invalid_expired_and_window);
    RUN_TEST(test_terminal_result_survives_recovery_and_id_not_reused);
    RUN_TEST(test_dispatch_intent_is_durable_and_blocks_recovered_redispatch);
    RUN_TEST(test_recovered_admission_without_intent_is_cancelled);
    RUN_TEST(test_success_requires_dispatch_and_finish_is_single_shot);
    RUN_TEST(test_active_capacity_is_bounded_and_terminal_frees_a_slot);
    RUN_TEST(test_oldest_terminal_entry_is_evicted_for_new_admission);
    RUN_TEST(test_write_failure_does_not_admit_or_consume_an_id);
    RUN_TEST(test_ambiguous_sync_failure_may_leave_a_durable_admission);
    RUN_TEST(test_full_journal_rejects_admission_without_fencing);
    RUN_TEST(test_terminal_commit_full_fences_further_admission);
    RUN_TEST(test_foreign_record_kind_fences_the_store);
    RUN_TEST(test_recording_uncertain_result_does_not_clear_recovery);
    RUN_TEST(test_recovered_dispatch_cannot_be_reconciled_as_success);
    RUN_TEST(test_unknown_volume_sentinels_survive_recovery);
    RUN_TEST(test_recovery_rejects_uncertain_terminal_without_intent);
    RUN_TEST(test_recovery_rejects_success_with_rejection);
    RUN_TEST(test_close_boundary_and_late_dispatch_are_rejected);
    RUN_TEST(test_atomic_binding_and_reservation_snapshot_roundtrip);
    RUN_TEST(test_invalid_binding_and_reservation_never_publish);
    RUN_TEST(test_torn_admission_never_publishes_partial_snapshot);
    RUN_TEST(test_legacy_journal_recovers_without_invented_metadata);
    RUN_TEST(test_crc_valid_bad_binding_metadata_fences_recovery);
    RUN_TEST(test_v1_historical_window_and_expiry_rules_remain_recoverable);
    RUN_TEST(test_v2_admission_rejects_legacy_dispatch_downgrade);
    RUN_TEST(test_terminal_recovery_classification_and_destination_unknown);
    RUN_TEST(test_recovery_gate_blocks_repeat_intent_but_allows_safety_results);
    RUN_TEST(test_uncertainty_survives_eviction_in_historical_journal);
    RUN_TEST(test_known_failed_recovery_does_not_clear_the_gate);
    RUN_TEST(test_terminal_recovery_marker_validation_and_legacy_conservatism);
    RUN_TEST(test_ambiguous_terminal_writes_never_publish_or_lose_recovery_evidence);
    RUN_TEST(test_required_identity_rejects_empty_erased_and_substituted_media);
    RUN_TEST(test_identity_provisioning_never_overwrites_existing_evidence);
    RUN_TEST(test_identity_marker_order_version_and_shape_are_strict);
    RUN_TEST(test_required_identity_cannot_be_adopted_from_bare_recovery);
    RUN_TEST(test_ambiguous_identity_provisioning_requires_verification_not_reformat);
    RUN_TEST(test_identity_provisioning_respects_subregion_bounds);
    RUN_TEST(test_run_guard_is_a_durable_barrier_not_an_operation_id);
    RUN_TEST(test_run_revocation_needs_no_new_io_and_survives_recovery);
    RUN_TEST(test_guard_cannot_retroactively_authorize_unsealed_history);
    RUN_TEST(test_guard_record_order_identity_and_time_are_validated);
    RUN_TEST(test_guard_write_failure_never_publishes_owner_claim);
    RUN_TEST(test_public_recovery_preserves_preclaim_abort_latch);
    return UNITY_END();
}
