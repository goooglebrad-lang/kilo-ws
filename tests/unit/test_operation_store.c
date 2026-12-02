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

static irr_operation_admission_t keyed_request(unsigned key)
{
    irr_operation_admission_t a = make_request();
    for (unsigned i = 0; i < 16u; ++i) a.request.client_key.bytes[i] = (uint8_t)(key + i);
    return a;
}

static void test_keyed_retry_lifecycle_and_byte_only_restart(void)
{
    provision_guard_fixture();
    irr_operation_store_t store;
    recover_guarded(&store);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_open_run_guard(&store, 0, NULL));
    irr_operation_admission_t a = keyed_request(1u);
    a.request.derived_window = true;
    irr_operation_id_t id = 99u;
    irr_operation_view_t view;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&store, &a, 1000, &id, &view));
    TEST_ASSERT_EQUAL_MEMORY(a.request.client_key.bytes, view.client_key.bytes, 16u);
    for (unsigned phase = 0; phase < 3u; ++phase) {
        uint8_t bytes[REGION];
        memcpy(bytes, g_backing, sizeof(bytes));
        uint32_t count = store.journal.count;
        irr_operation_admission_t retry = a;
        retry.request.window_start_us = 9000;
        retry.request.window_close_us = 10000;
        retry.request.expiry_us = 11000;
        retry.reserved_ul = 9000u; /* not a second reservation */
        retry.binding.pc_serial = 8u; /* original immutable binding wins */
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_DUPLICATE,
            irr_operation_store_admit(&store, &retry, 9000, &id, &view));
        TEST_ASSERT_EQUAL_UINT64(1u, id);
        TEST_ASSERT_EQUAL_UINT32(count, store.journal.count);
        TEST_ASSERT_EQUAL_MEMORY(bytes, g_backing, sizeof(bytes));
        irr_operation_store_t cold;
        recover_guarded(&cold); /* only media bytes and trusted external identity */
        TEST_ASSERT_TRUE(cold.ready);
        TEST_ASSERT_TRUE(irr_operation_store_control_suspended(&cold));
        irr_operation_store_entry_t entry;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_lookup_key(&cold, &retry.request, &entry));
        TEST_ASSERT_EQUAL_UINT64(1u, entry.view.id);
        TEST_ASSERT_EQUAL_UINT32(2u, entry.binding.pc_serial);
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_DUPLICATE,
            irr_operation_store_admit(&cold, &retry, 9000, &id, &view));
        if (phase == 0u) {
            TEST_ASSERT_FALSE(entry.dispatch_intent);
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
                irr_operation_store_dispatch_intent(&store, id, IRR_OP_PHASE_OPENING, 2000, NULL));
        } else if (phase == 1u) {
            TEST_ASSERT_TRUE(entry.dispatch_intent);
            TEST_ASSERT_FALSE(entry.terminal_committed);
            irr_operation_result_t result = make_result(id, IRR_OP_OUTCOME_SUCCESS, 3000);
            result.common_meter_ul = 4321u;
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
                irr_operation_store_finish(&store, &result, NULL));
        } else {
            TEST_ASSERT_TRUE(entry.terminal_committed);
            TEST_ASSERT_EQUAL_UINT64(4321u, view.common_meter_ul);
        }
    }
}

static void test_key_conflicts_and_error_outputs_unchanged(void)
{
    reset_media();
    irr_operation_store_t store;
    (void)reopen_store(&store);
    irr_operation_admission_t a = keyed_request(1u);
    a.request.civil_open_epoch_s = 100;
    a.request.civil_close_epoch_s = 200;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&store, &a, 1000, NULL, NULL));
    for (unsigned field = 0; field < 9u; ++field) {
        irr_operation_admission_t b = a;
        switch (field) {
        case 0: b.request.zone_id++; break;
        case 1: b.request.expected_config_revision++; break;
        case 2: b.request.trigger = IRR_OP_TRIGGER_SCHEDULED; break;
        case 3: b.request.requested_volume_ul++; break;
        case 4: b.request.window_start_us++; break;
        case 5: b.request.window_close_us--; break;
        case 6: b.request.civil_open_epoch_s++; break;
        case 7: b.request.civil_close_epoch_s++; break;
        default: b.request.derived_window = true; break;
        }
        irr_operation_id_t id = 99u;
        irr_operation_view_t view, before;
        memset(&view, 0xA5, sizeof(view));
        before = view;
        irr_operation_store_entry_t entry, entry_before;
        memset(&entry, 0x5A, sizeof(entry));
        entry_before = entry;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_CONFLICT,
            irr_operation_store_lookup_key(&store, &b.request, &entry));
        TEST_ASSERT_EQUAL_MEMORY(&entry_before, &entry, sizeof(entry));
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_CONFLICT,
            irr_operation_store_admit(&store, &b, 1000, &id, &view));
        TEST_ASSERT_EQUAL_UINT64(99u, id);
        TEST_ASSERT_EQUAL_MEMORY(&before, &view, sizeof(view));
        TEST_ASSERT_EQUAL_UINT32(1u, store.journal.count);
    }
    a.request.client_key.bytes[15]++;
    irr_operation_store_entry_t entry, before;
    memset(&entry, 0xA5, sizeof(entry));
    before = entry;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_KEY_NOT_RETAINED,
        irr_operation_store_lookup_key(&store, &a.request, &entry));
    TEST_ASSERT_EQUAL_MEMORY(&before, &entry, sizeof(entry));
}

static void test_keyed_terminals_outlive_eight_slot_eviction(void)
{
    reset_media();
    irr_operation_store_t store;
    (void)reopen_store(&store);
    for (unsigned i = 1u; i <= 12u; ++i) {
        irr_operation_admission_t a = keyed_request(i);
        irr_operation_id_t id;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_admit(&store, &a, 1000, &id, NULL));
        irr_operation_result_t result = make_result(id, IRR_OP_OUTCOME_CANCELLED, 2000);
        result.common_meter_ul = i;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_finish(&store, &result, NULL));
    }
    for (unsigned boot = 0; boot < 2u; ++boot) {
        irr_operation_store_entry_t entry;
        TEST_ASSERT_FALSE(irr_operation_store_get(&store, 1u, &entry));
        uint32_t count = store.journal.count;
        for (unsigned i = 1u; i <= 12u; ++i) {
            irr_operation_admission_t a = keyed_request(i);
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
                irr_operation_store_lookup_key(&store, &a.request, &entry));
            TEST_ASSERT_EQUAL_UINT64(i, entry.view.id);
            TEST_ASSERT_TRUE(entry.terminal_committed);
            TEST_ASSERT_EQUAL_UINT64(i, entry.view.common_meter_ul);
            irr_operation_id_t id = 99u;
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_DUPLICATE,
                irr_operation_store_admit(&store, &a, 2000000, &id, NULL));
            TEST_ASSERT_EQUAL_UINT64(i, id);
            TEST_ASSERT_EQUAL_UINT32(count, store.journal.count);
        }
        TEST_ASSERT_EQUAL_UINT64(13u, store.next_id);
        (void)reopen_store(&store);
    }
}

static void test_keyed_schema_reserved_bits_and_legacy_formats(void)
{
    reset_media();
    irr_operation_store_t store;
    (void)reopen_store(&store);
    irr_operation_admission_t a = keyed_request(1u);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&store, &a, 1000, NULL, NULL));
    uint8_t original[128], len;
    TEST_ASSERT_EQUAL_UINT32(127u, irr_journal_decode(g_backing, REGION, NULL, NULL, original, &len));
    TEST_ASSERT_EQUAL_UINT8(112u, len);
    TEST_ASSERT_EQUAL_UINT8(4u, original[0]);
    TEST_ASSERT_EQUAL_MEMORY(a.request.client_key.bytes, original + 95, 16u);
    for (unsigned variant = 0; variant < 7u; ++variant) {
        reset_media();
        irr_journal_t journal;
        irr_journal_init(&journal, &g_media, 0u, REGION);
        (void)irr_journal_recover(&journal);
        uint8_t p[128];
        memcpy(p, original, len);
        uint8_t n = len;
        switch (variant) {
        case 0: p[111] = 2u; break;
        case 1: memset(p + 95, 0, 16u); break;
        case 2: n--; break;
        case 3: p[0] = 3u; break;
        case 4: p[1] = IRR_OP_TRIGGER_SCHEDULED; p[111] = 1u; break;
        case 5: p[0] = 2u; n = 95u; break; /* actual prior v2 schema */
        default: p[0] = 2u; break; /* v2 tag with v4 length is not v2 */
        }
        TEST_ASSERT_NOT_EQUAL_UINT64(0u, irr_journal_append(&journal, IRR_JOURNAL_KIND_OP_ADMIT, p, n));
        (void)reopen_store(&store);
        if (variant == 5u) {
            TEST_ASSERT_TRUE(store.ready);
            irr_operation_store_entry_t entry;
            TEST_ASSERT_TRUE(irr_operation_store_get(&store, 1u, &entry));
            TEST_ASSERT_FALSE(irr_operation_client_key_valid(&entry.request.client_key));
            irr_operation_result_t result = make_result(1u, IRR_OP_OUTCOME_CANCELLED, 2000);
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
                irr_operation_store_finish(&store, &result, NULL)); /* real terminal v3 */
            TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&store));
            TEST_ASSERT_TRUE(store.ready);
        } else {
            TEST_ASSERT_FALSE(store.ready);
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_CORRUPT, store.status);
        }
    }
}

static void test_keyed_ambiguity_torn_and_sync_failure(void)
{
    for (unsigned cut = 0; cut <= 127u; ++cut) {
        reset_media();
        irr_operation_store_t store;
        (void)reopen_store(&store);
        irr_operation_admission_t a = keyed_request(1u);
        a.request.derived_window = true;
        if (cut < 127u) g_media.fault.tear_write_after = cut;
        else g_media.fault.fail_sync = true;
        irr_operation_id_t id = 99u;
        irr_operation_view_t view, before;
        memset(&view, 0xA5, sizeof(view));
        before = view;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STORAGE,
            irr_operation_store_admit(&store, &a, 1000, &id, &view));
        TEST_ASSERT_EQUAL_UINT64(99u, id);
        TEST_ASSERT_EQUAL_MEMORY(&before, &view, sizeof(view));
        irr_operation_store_entry_t entry, prior;
        memset(&entry, 0xA5, sizeof(entry));
        prior = entry;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STORAGE,
            irr_operation_store_lookup_key(&store, &a.request, &entry));
        TEST_ASSERT_EQUAL_MEMORY(&prior, &entry, sizeof(entry));
        irr_fault_reset(&g_media.fault);
        (void)reopen_store(&store);
        if (store.ready && store.active_count == 1u) {
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_DUPLICATE,
                irr_operation_store_admit(&store, &a, 2000, &id, NULL));
            TEST_ASSERT_EQUAL_UINT64(1u, id);
            TEST_ASSERT_EQUAL_UINT64(2u, store.next_id);
        } else if (cut != 0u) TEST_ASSERT_FALSE(store.ready);
        if (cut == 127u) TEST_ASSERT_TRUE(store.ready);
    }
}

static void test_keyed_full_exhaustion_and_lookup_read_failure(void)
{
    reset_media();
    irr_operation_store_t store;
    irr_operation_store_init(&store, &g_media, 0u, 127u);
    (void)irr_operation_store_recover(&store);
    irr_operation_admission_t a = keyed_request(1u), b = keyed_request(2u);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&store, &a, 1000, NULL, NULL));
    irr_operation_id_t id = 99u;
    irr_operation_view_t view, before;
    memset(&view, 0xA5, sizeof(view));
    before = view;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_FULL,
        irr_operation_store_admit(&store, &b, 1000, &id, &view));
    TEST_ASSERT_EQUAL_UINT64(99u, id);
    TEST_ASSERT_EQUAL_MEMORY(&before, &view, sizeof(view));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_DUPLICATE,
        irr_operation_store_admit(&store, &a, 1000, &id, NULL));
    store.next_id = UINT64_MAX;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_EXHAUSTED,
        irr_operation_store_admit(&store, &b, 1000, NULL, NULL));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_DUPLICATE,
        irr_operation_store_admit(&store, &a, 1000, NULL, NULL));
    store.next_id = 2u;
    store.journal.next_seq = UINT64_MAX;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_EXHAUSTED,
        irr_operation_store_admit(&store, &b, 1000, NULL, NULL));
    g_media.fault.fail_read_off = 0u;
    irr_operation_store_entry_t entry, entry_before;
    memset(&entry, 0xA5, sizeof(entry));
    entry_before = entry;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STORAGE,
        irr_operation_store_lookup_key(&store, &a.request, &entry));
    TEST_ASSERT_EQUAL_MEMORY(&entry_before, &entry, sizeof(entry));
    TEST_ASSERT_FALSE(store.ready);
}

typedef struct {
    unsigned applied;
    uint8_t last;
    bool reject_apply;
} policy_context_t;

static bool test_policy_codec(void *ctx, const uint8_t *bytes, uint8_t len, bool apply)
{
    policy_context_t *p = ctx;
    if (len != 2u || bytes[0] != 1u || bytes[1] > 9u) return false;
    if (apply) {
        if (p->reject_apply) return false;
        p->applied++;
        p->last = bytes[1];
    }
    return true;
}

static void test_policy_single_writer_validation_replay_and_key_scan(void)
{
    provision_guard_fixture();
    policy_context_t ctx = {0};
    irr_operation_store_t store;
    irr_operation_store_init(&store, &g_media, 0u, REGION);
    TEST_ASSERT_TRUE(irr_operation_store_set_policy_callback(&store, test_policy_codec, &ctx));
    TEST_ASSERT_TRUE(irr_operation_store_require_identity(&store, &identity_a));
    TEST_ASSERT_TRUE(irr_operation_store_require_run_guard(&store));
    (void)irr_operation_store_recover(&store);
    TEST_ASSERT_FALSE(irr_operation_store_set_policy_callback(&store, test_policy_codec, &ctx));
    const uint8_t one[] = {1u, 1u}, two[] = {1u, 2u}, bad[] = {1u, 255u};
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_SUSPENDED,
        irr_operation_store_append_policy(&store, one, sizeof(one)));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_open_run_guard(&store, 0, NULL));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_ARGUMENT,
        irr_operation_store_append_policy(&store, bad, sizeof(bad)));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_ARGUMENT,
        irr_operation_store_append_policy(&store, one, 0u));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_append_policy(&store, one, sizeof(one)));
    irr_operation_admission_t a = keyed_request(1u);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&store, &a, 1000, NULL, NULL));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_append_policy(&store, two, sizeof(two)));
    TEST_ASSERT_EQUAL_UINT32(0u, ctx.applied);
    (void)irr_operation_store_recover(&store);
    TEST_ASSERT_TRUE(store.ready);
    TEST_ASSERT_TRUE(irr_operation_store_control_suspended(&store));
    irr_operation_store_entry_t entry;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_find_key(&store, &a.request.client_key, &entry));
    TEST_ASSERT_EQUAL_UINT64(1u, entry.view.id);
    TEST_ASSERT_EQUAL_UINT32(0u, ctx.applied);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_visit_policy(&store));
    TEST_ASSERT_EQUAL_UINT32(2u, ctx.applied);
    TEST_ASSERT_EQUAL_UINT8(2u, ctx.last);
    TEST_ASSERT_EQUAL_UINT64(2u, store.next_id); /* policy sequence never allocates IDs */
    ctx.reject_apply = true;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_CORRUPT,
        irr_operation_store_visit_policy(&store));
    TEST_ASSERT_FALSE(store.ready);
    irr_operation_store_t no_codec;
    recover_guarded(&no_codec);
    TEST_ASSERT_FALSE(no_codec.ready);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_CORRUPT, no_codec.status);
}

static void test_policy_ambiguous_append_and_malformed_record_fail_closed(void)
{
    for (unsigned variant = 0; variant < 3u; ++variant) {
        reset_media();
        irr_operation_store_t store;
        policy_context_t ctx = {0};
        irr_operation_store_init(&store, &g_media, 0u, variant == 2u ? 16u : REGION);
        TEST_ASSERT_TRUE(irr_operation_store_set_policy_callback(&store, test_policy_codec, &ctx));
        (void)irr_operation_store_recover(&store);
        const uint8_t payload[] = {1u, 3u};
        if (variant == 0u) {
            g_media.fault.fail_sync = true;
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STORAGE,
                irr_operation_store_append_policy(&store, payload, sizeof(payload)));
            TEST_ASSERT_FALSE(store.ready);
            irr_fault_reset(&g_media.fault);
            (void)irr_operation_store_recover(&store);
            TEST_ASSERT_TRUE(store.ready);
            TEST_ASSERT_EQUAL_UINT32(0u, ctx.applied);
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_visit_policy(&store));
            TEST_ASSERT_EQUAL_UINT32(1u, ctx.applied);
        } else if (variant == 1u) {
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
                irr_operation_store_append_policy(&store, payload, sizeof(payload)));
            const uint8_t bad[] = {2u, 3u};
            TEST_ASSERT_NOT_EQUAL_UINT64(0u, irr_journal_append(&store.journal,
                IRR_JOURNAL_KIND_OP_POLICY, bad, sizeof(bad)));
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_CORRUPT,
                irr_operation_store_visit_policy(&store));
            TEST_ASSERT_EQUAL_UINT32(0u, ctx.applied); /* validate entire journal first */
            (void)irr_operation_store_recover(&store);
            TEST_ASSERT_FALSE(store.ready);
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_CORRUPT, store.status);
            TEST_ASSERT_EQUAL_UINT32(0u, ctx.applied);
        } else {
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_FULL,
                irr_operation_store_append_policy(&store, payload, sizeof(payload)));
            TEST_ASSERT_TRUE(store.ready);
            TEST_ASSERT_EQUAL_UINT32(0u, store.journal.count);
        }
    }
}

static void test_recovered_highwater_never_reused_and_duplicate_remains_readable(void)
{
    reset_media();
    irr_operation_store_t store;
    (void)reopen_store(&store);
    irr_operation_admission_t a = keyed_request(1u);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&store, &a, 1000, NULL, NULL));
    uint8_t payload[128], len;
    TEST_ASSERT_EQUAL_UINT32(127u,
        irr_journal_decode(g_backing, REGION, NULL, NULL, payload, &len));
    put_test_u64(payload + 2, UINT64_MAX - 1u);
    reset_media();
    irr_journal_t journal;
    irr_journal_init(&journal, &g_media, 0u, REGION);
    (void)irr_journal_recover(&journal);
    TEST_ASSERT_NOT_EQUAL_UINT64(0u,
        irr_journal_append(&journal, IRR_JOURNAL_KIND_OP_ADMIT, payload, len));
    TEST_ASSERT_EQUAL_UINT32(1u, reopen_store(&store));
    TEST_ASSERT_TRUE(store.ready);
    TEST_ASSERT_EQUAL_UINT64(UINT64_MAX, store.next_id);
    irr_operation_result_t result = make_result(UINT64_MAX - 1u, IRR_OP_OUTCOME_CANCELLED, 2000);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_finish(&store, &result, NULL));
    TEST_ASSERT_EQUAL_UINT32(0u, reopen_store(&store));
    irr_operation_id_t id = 99u;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_DUPLICATE,
        irr_operation_store_admit(&store, &a, 2000000, &id, NULL));
    TEST_ASSERT_EQUAL_UINT64(UINT64_MAX - 1u, id);
    irr_operation_admission_t b = keyed_request(2u);
    id = 99u;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_EXHAUSTED,
        irr_operation_store_admit(&store, &b, 1000, &id, NULL));
    TEST_ASSERT_EQUAL_UINT64(99u, id);
    TEST_ASSERT_EQUAL_UINT64(UINT64_MAX, store.next_id);
}

static void test_find_id_retains_unkeyed_evicted_history_and_suspended_reads(void)
{
    provision_guard_fixture();
    irr_operation_store_t store;
    policy_context_t ctx = {0};
    irr_operation_store_init(&store, &g_media, 0u, REGION);
    TEST_ASSERT_TRUE(irr_operation_store_set_policy_callback(&store, test_policy_codec, &ctx));
    TEST_ASSERT_TRUE(irr_operation_store_require_identity(&store, &identity_a));
    TEST_ASSERT_TRUE(irr_operation_store_require_run_guard(&store));
    (void)irr_operation_store_recover(&store);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_open_run_guard(&store, 0, NULL));
    const uint8_t policy[] = {1u, 4u};
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_append_policy(&store, policy, sizeof(policy)));
    for (unsigned i = 1u; i <= 12u; ++i) {
        irr_operation_admission_t a = i % 2u == 0u ? keyed_request(i) : make_request();
        a.request.zone_id = i;
        a.request.requested_volume_ul += i;
        a.binding.physical_outlet = (uint8_t)(i % 4u);
        a.reserved_ul = 10000u + i;
        irr_operation_id_t id = 0u;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_admit(&store, &a, 1000 + i, &id, NULL));
        TEST_ASSERT_EQUAL_UINT64(i, id);
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_dispatch_intent(&store, id, IRR_OP_PHASE_OPENING, 2000 + i, NULL));
        irr_operation_result_t result = make_result(id, IRR_OP_OUTCOME_SUCCESS, 3000 + i);
        result.common_meter_ul = 4000u + i;
        result.estimated_destination_ul = 3900u + i;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_finish(&store, &result, NULL));
    }
    irr_operation_admission_t active = make_request();
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&store, &active, 5000, NULL, NULL));
    ctx.reject_apply = true; /* queries must only validate policy, never apply */
    for (unsigned boot = 0; boot < 2u; ++boot) {
        irr_operation_store_entry_t entry;
        TEST_ASSERT_FALSE(irr_operation_store_get(&store, 1u, &entry));
        TEST_ASSERT_FALSE(irr_operation_store_get(&store, 2u, &entry));
        uint8_t before[REGION];
        memcpy(before, g_backing, sizeof(before));
        uint32_t count = store.journal.count;
        for (unsigned i = 1u; i <= 12u; ++i) {
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
                irr_operation_store_find_id(&store, i, &entry));
            TEST_ASSERT_EQUAL_UINT64(i, entry.view.id);
            TEST_ASSERT_EQUAL_UINT64(i, entry.request.zone_id);
            TEST_ASSERT_EQUAL_UINT64(5000u + i, entry.request.requested_volume_ul);
            TEST_ASSERT_EQUAL_UINT64(10000u + i, entry.view.reserved_ul);
            TEST_ASSERT_EQUAL_UINT32(2u, entry.binding.pc_serial);
            TEST_ASSERT_EQUAL_UINT8(i % 4u, entry.binding.physical_outlet);
            TEST_ASSERT_EQUAL_INT(i % 2u == 0u,
                irr_operation_client_key_valid(&entry.request.client_key));
            TEST_ASSERT_TRUE(entry.dispatch_intent);
            TEST_ASSERT_TRUE(entry.terminal_committed);
            TEST_ASSERT_EQUAL_INT(IRR_OP_PHASE_TERMINAL, entry.view.phase);
            TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_SUCCESS, entry.view.outcome);
            TEST_ASSERT_EQUAL_UINT64(4000u + i, entry.view.common_meter_ul);
            TEST_ASSERT_EQUAL_UINT64(3900u + i, entry.view.estimated_destination_ul);
            TEST_ASSERT_EQUAL_INT64(3000 + i, entry.view.finished_us);
            TEST_ASSERT_FALSE(entry.recovery_required);
        }
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_find_id(&store, 13u, &entry));
        TEST_ASSERT_FALSE(entry.terminal_committed);
        TEST_ASSERT_EQUAL_INT(boot == 0u ? IRR_OPERATION_STORE_RECOVERY_NONE :
            IRR_OPERATION_STORE_RECOVERY_CANCELLED_BEFORE_DISPATCH, entry.recovery);
        TEST_ASSERT_EQUAL_UINT32(count, store.journal.count);
        TEST_ASSERT_EQUAL_UINT32(1u, store.active_count);
        TEST_ASSERT_EQUAL_UINT64(14u, store.next_id);
        TEST_ASSERT_EQUAL_MEMORY(before, g_backing, sizeof(before));
        TEST_ASSERT_EQUAL_UINT32(0u, ctx.applied);
        TEST_ASSERT_EQUAL_UINT32(1u, irr_operation_store_recover(&store));
        TEST_ASSERT_TRUE(store.ready);
        TEST_ASSERT_TRUE(irr_operation_store_control_suspended(&store));
    }
}

static void test_find_id_absent_and_invalid_arguments_preserve_output(void)
{
    reset_media();
    irr_operation_store_t store;
    irr_operation_store_init(&store, &g_media, 0u, REGION);
    irr_operation_store_entry_t entry, before;
    memset(&entry, 0xA5, sizeof(entry));
    before = entry;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_NOT_RECOVERED,
        irr_operation_store_find_id(&store, 1u, &entry));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_ARGUMENT,
        irr_operation_store_find_id(NULL, 1u, &entry));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_ARGUMENT,
        irr_operation_store_find_id(&store, 0u, &entry));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_ARGUMENT,
        irr_operation_store_find_id(&store, 1u, NULL));
    (void)irr_operation_store_recover(&store);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_NOT_FOUND,
        irr_operation_store_find_id(&store, 1u, &entry));
    irr_operation_admission_t a = make_request();
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&store, &a, 1000, NULL, NULL));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_NOT_FOUND,
        irr_operation_store_find_id(&store, 2u, &entry));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_NOT_FOUND,
        irr_operation_store_find_id(&store, UINT64_MAX, &entry));
    TEST_ASSERT_EQUAL_MEMORY(&before, &entry, sizeof(entry));
    TEST_ASSERT_TRUE(store.ready);
    TEST_ASSERT_EQUAL_UINT32(1u, store.active_count);
    TEST_ASSERT_EQUAL_UINT64(2u, store.next_id);
}

static void test_find_id_validates_all_history_and_fences_failures(void)
{
    for (unsigned variant = 0; variant < 6u; ++variant) {
        reset_media();
        irr_operation_store_t store;
        policy_context_t ctx = {0};
        irr_operation_store_init(&store, &g_media, 0u, REGION);
        TEST_ASSERT_TRUE(irr_operation_store_set_policy_callback(&store, test_policy_codec, &ctx));
        (void)irr_operation_store_recover(&store);
        irr_operation_admission_t a = make_request();
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_admit(&store, &a, 1000, NULL, NULL));
        irr_operation_result_t result = make_result(1u, IRR_OP_OUTCOME_CANCELLED, 2000);
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_finish(&store, &result, NULL));
        irr_operation_store_status_t expected = IRR_OPERATION_STORE_ERR_CORRUPT;
        if (variant == 0u) {
            g_backing[20] ^= 1u; /* CRC-invalid ADMIT */
        } else if (variant == 1u) {
            const uint8_t wrong[] = {1u};
            TEST_ASSERT_NOT_EQUAL_UINT64(0u, irr_journal_append(&store.journal,
                IRR_JOURNAL_KIND_OP_START, wrong, sizeof(wrong)));
        } else if (variant == 2u) {
            /* CRC-valid, but a second terminal is not credible history. */
            TEST_ASSERT_NOT_EQUAL_UINT64(0u, append_raw_terminal(&store.journal,
                1u, IRR_OP_OUTCOME_CANCELLED, IRR_OP_REJECT_NONE, 3000));
        } else if (variant == 3u) {
            const uint8_t bad_policy[] = {2u, 1u};
            TEST_ASSERT_NOT_EQUAL_UINT64(0u, irr_journal_append(&store.journal,
                IRR_JOURNAL_KIND_OP_POLICY, bad_policy, sizeof(bad_policy)));
        } else {
            g_media.fault.fail_read_off = variant == 4u ? 0u : store.journal.head - 1u;
            expected = IRR_OPERATION_STORE_ERR_STORAGE;
        }
        uint8_t bytes[REGION];
        memcpy(bytes, g_backing, sizeof(bytes));
        irr_operation_store_entry_t entry, before;
        memset(&entry, 0xA5, sizeof(entry));
        before = entry;
        TEST_ASSERT_EQUAL_INT(expected,
            irr_operation_store_find_id(&store, variant % 2u == 0u ? 1u : 99u, &entry));
        TEST_ASSERT_EQUAL_MEMORY(&before, &entry, sizeof(entry));
        TEST_ASSERT_FALSE(store.ready);
        TEST_ASSERT_EQUAL_INT(expected, store.status);
        TEST_ASSERT_EQUAL_UINT64(2u, store.next_id);
        TEST_ASSERT_EQUAL_UINT32(0u, ctx.applied);
        TEST_ASSERT_EQUAL_MEMORY(bytes, g_backing, sizeof(bytes));
        irr_fault_reset(&g_media.fault);
        TEST_ASSERT_EQUAL_INT(expected, irr_operation_store_find_id(&store, 1u, &entry));
        TEST_ASSERT_EQUAL_MEMORY(&before, &entry, sizeof(entry));
    }
}

static irr_operation_budget_t g_budget_workspace, g_budget_reopen_workspace;

static irr_operation_budget_profile_t budget_profile_fixture(void)
{
    irr_operation_budget_profile_t p = {0};
    p.id = 7u;
    p.capacity_ul = 100000u;
    p.reserve_ul = 1000u;
    p.count = 1u;
    p.zones[0].zone_id = 1u;
    p.zones[0].rolling_cap_ul = 90000u;
    return p;
}

static void recover_budget_fixture(irr_operation_store_t *store, irr_operation_budget_t *workspace)
{
    irr_operation_store_init(store, &g_media, 0u, REGION);
    TEST_ASSERT_TRUE(irr_operation_store_set_budget_workspace(store, workspace));
    TEST_ASSERT_TRUE(irr_operation_store_require_budget(store, true));
    TEST_ASSERT_TRUE(irr_operation_store_require_identity(store, &identity_a));
    TEST_ASSERT_TRUE(irr_operation_store_require_run_guard(store));
    (void)irr_operation_store_recover(store);
}

static void provision_budget_fixture(irr_operation_store_t *store,
    const irr_operation_budget_profile_t *profile, bool inventory)
{
    provision_guard_fixture();
    recover_budget_fixture(store, &g_budget_workspace);
    TEST_ASSERT_TRUE(store->ready);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_configure_budget(store, profile, true));
    if (inventory) {
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_reconcile_tank(store, profile->capacity_ul, 0, true));
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_open_run_guard(store, 0, NULL));
    }
}

static irr_operation_admission_t budget_request(unsigned key)
{
    irr_operation_admission_t a = keyed_request(key);
    a.request.zone_id = 1u;
    a.request.requested_volume_ul = 100u;
    a.request.window_close_us = IRR_TIME_NEVER;
    a.request.expiry_us = INT64_MAX - 1;
    a.reserved_ul = 0u; /* the store, not this caller, performs the reservation */
    return a;
}

static void finish_budget(irr_operation_store_t *store, irr_operation_id_t id,
    irr_operation_outcome_t outcome, uint64_t amount, irr_time_us now)
{
    irr_operation_result_t result = make_result(id, outcome, now);
    result.meter_qualified = true;
    result.isolation_quality = IRR_ISOLATION_HYDRAULIC;
    result.common_meter_ul = amount;
    result.uncertain_ul = 0u;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_finish(store, &result, NULL));
}

static void test_atomic_budget_admit_dispatch_settlement_and_duplicates(void)
{
    irr_operation_budget_profile_t profile = budget_profile_fixture();
    irr_operation_store_t store;
    provision_budget_fixture(&store, &profile, true);
    irr_budget_t before, after;
    TEST_ASSERT_TRUE(irr_operation_store_budget_snapshot(&store, &before));
    irr_operation_admission_t a = budget_request(1u);
    uint32_t head = store.journal.head, count = store.journal.count;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_check_budget(&store, &a, 1000));
    TEST_ASSERT_TRUE(irr_operation_store_budget_snapshot(&store, &after));
    TEST_ASSERT_EQUAL_MEMORY(&before, &after, sizeof(before));
    TEST_ASSERT_EQUAL_UINT32(head, store.journal.head);
    irr_operation_id_t id;
    irr_operation_view_t view;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&store, &a, 1000, &id, &view));
    TEST_ASSERT_EQUAL_UINT64(1u, id);
    TEST_ASSERT_EQUAL_UINT64(100u, view.reserved_ul);
    TEST_ASSERT_EQUAL_UINT32(count + 1u, store.journal.count);
    uint8_t payload[128], len;
    TEST_ASSERT_EQUAL_UINT32(136u, irr_journal_decode(g_backing + head, REGION - head,
        NULL, NULL, payload, &len));
    TEST_ASSERT_EQUAL_UINT8(121u, len);
    TEST_ASSERT_EQUAL_UINT8(5u, payload[0]);
    TEST_ASSERT_EQUAL_UINT8(7u, payload[112]);
    TEST_ASSERT_EQUAL_UINT8(0u, payload[120]);
    for (unsigned phase = 0; phase < 3u; ++phase) {
        TEST_ASSERT_TRUE(irr_operation_store_budget_snapshot(&store, &before));
        count = store.journal.count;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_DUPLICATE,
            irr_operation_store_check_budget(&store, &a, 1000));
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_DUPLICATE,
            irr_operation_store_admit(&store, &a, 1000, &id, &view));
        TEST_ASSERT_TRUE(irr_operation_store_budget_snapshot(&store, &after));
        TEST_ASSERT_EQUAL_MEMORY(&before, &after, sizeof(before));
        TEST_ASSERT_EQUAL_UINT32(count, store.journal.count);
        if (phase == 0u) {
            TEST_ASSERT_EQUAL_UINT64(98900u, irr_budget_spendable(&after));
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
                irr_operation_store_dispatch_intent(&store, id, IRR_OP_PHASE_OPENING, 2000, NULL));
        } else if (phase == 1u) {
            finish_budget(&store, id, IRR_OP_OUTCOME_CANCELLED, 250u, 3000);
        } else {
            TEST_ASSERT_EQUAL_UINT64(250u, after.lifetime_consumed_ul);
            TEST_ASSERT_EQUAL_UINT64(99750u, after.available_ul);
        }
    }
    irr_operation_store_t cold;
    recover_budget_fixture(&cold, &g_budget_reopen_workspace);
    TEST_ASSERT_TRUE(cold.ready);
    TEST_ASSERT_TRUE(irr_operation_store_control_suspended(&cold));
    TEST_ASSERT_TRUE(irr_operation_store_budget_snapshot(&cold, &after));
    TEST_ASSERT_EQUAL_UINT64(99750u, after.available_ul);
    TEST_ASSERT_EQUAL_UINT64(250u, after.lifetime_consumed_ul);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_DUPLICATE,
        irr_operation_store_admit(&cold, &a, 1000, &id, &view));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_rebase_budget(&cold, 0));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STATE,
        irr_operation_store_reconcile_tank(&cold, 100000u, 0, true));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_SUSPENDED,
        irr_operation_store_open_run_guard(&cold, 0, NULL));
}

static void test_budget_configuration_unknown_inventory_freeze_and_legacy_refusal(void)
{
    irr_operation_store_t store;
    irr_operation_budget_profile_t p = budget_profile_fixture();
    provision_budget_fixture(&store, &p, false);
    irr_budget_t snapshot;
    TEST_ASSERT_TRUE(irr_operation_store_budget_snapshot(&store, &snapshot));
    TEST_ASSERT_FALSE(snapshot.tank_known);
    TEST_ASSERT_EQUAL_UINT64(0u, snapshot.available_ul);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_BUDGET_PROFILE,
        irr_operation_store_open_run_guard(&store, 0, NULL));
    uint32_t count = store.journal.count;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_configure_budget(&store, &p, false));
    TEST_ASSERT_EQUAL_UINT32(count, store.journal.count);
    p.zones[0].rolling_cap_ul--;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_BUDGET_PROFILE,
        irr_operation_store_configure_budget(&store, &p, true));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STATE,
        irr_operation_store_reconcile_tank(&store, 100000u, 0, false));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_ARGUMENT,
        irr_operation_store_reconcile_tank(&store, 100001u, 0, true));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_reconcile_tank(&store, 80000u, 0, true));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STATE,
        irr_operation_store_reconcile_tank(&store, 100000u, 0, true));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_open_run_guard(&store, 0, NULL));
    recover_budget_fixture(&store, &g_budget_workspace);
    TEST_ASSERT_TRUE(store.ready);
    TEST_ASSERT_TRUE(irr_operation_store_budget_snapshot(&store, &snapshot));
    TEST_ASSERT_EQUAL_UINT64(80000u, snapshot.available_ul);

    /* Existing unbudgeted evidence is readable, never silently upgraded. */
    reset_media();
    (void)reopen_store(&store);
    irr_operation_admission_t legacy = make_request();
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&store, &legacy, 1000, NULL, NULL));
    irr_operation_store_init(&store, &g_media, 0u, REGION);
    TEST_ASSERT_TRUE(irr_operation_store_set_budget_workspace(&store, &g_budget_workspace));
    TEST_ASSERT_TRUE(irr_operation_store_require_budget(&store, true));
    TEST_ASSERT_EQUAL_UINT32(1u, irr_operation_store_recover(&store));
    TEST_ASSERT_TRUE(store.ready);
    irr_operation_store_entry_t entry;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_find_id(&store, 1u, &entry));
    TEST_ASSERT_FALSE(irr_operation_store_budget_snapshot(&store, &snapshot));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_BUDGET_PROFILE,
        irr_operation_store_admit(&store, &legacy, 2000, NULL, NULL));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STATE,
        irr_operation_store_dispatch_intent(&store, 1u, IRR_OP_PHASE_OPENING, 2000, NULL));
}

static void test_budget_sixteen_debits_outlive_eight_results_and_cold_rebase(void)
{
    irr_operation_store_t store;
    irr_operation_budget_profile_t p = budget_profile_fixture();
    provision_budget_fixture(&store, &p, true);
    for (unsigned i = 1u; i <= 16u; ++i) {
        irr_operation_admission_t a = budget_request(i);
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_admit(&store, &a, 1000 + 3u * i, NULL, NULL));
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_dispatch_intent(&store, i, IRR_OP_PHASE_OPENING, 1001 + 3u * i, NULL));
        finish_budget(&store, i, IRR_OP_OUTCOME_SUCCESS, 100u, 1002 + 3u * i);
    }
    irr_operation_admission_t extra = budget_request(17u);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_FULL,
        irr_operation_store_check_budget(&store, &extra, 2000));
    irr_operation_store_entry_t entry;
    TEST_ASSERT_FALSE(irr_operation_store_get(&store, 1u, &entry));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_find_id(&store, 1u, &entry));
    for (unsigned boot = 0; boot < 2u; ++boot) {
        recover_budget_fixture(&store, &g_budget_workspace);
        TEST_ASSERT_TRUE(store.ready);
        TEST_ASSERT_TRUE(store.budget->rebase_required);
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_rebase_budget(&store, 0));
        uint32_t count = store.journal.count;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_rebase_budget(&store, 100));
        TEST_ASSERT_EQUAL_UINT32(count, store.journal.count); /* no second same-boot rebase */
        irr_budget_t snapshot;
        TEST_ASSERT_TRUE(irr_operation_store_budget_snapshot(&store, &snapshot));
        TEST_ASSERT_EQUAL_UINT64(98400u, snapshot.available_ul);
        TEST_ASSERT_EQUAL_UINT64(1600u, snapshot.lifetime_consumed_ul);
        TEST_ASSERT_EQUAL_UINT64(16u, snapshot.high_water_id);
        unsigned occupied = 0u;
        for (unsigned i = 0; i < IRR_BUDGET_SLOTS; ++i) {
            if (snapshot.entries[i].id != 0u) {
                occupied++;
                TEST_ASSERT_TRUE(snapshot.entries[i].terminal);
                TEST_ASSERT_EQUAL_INT64(0, snapshot.entries[i].finished_us);
            }
        }
        TEST_ASSERT_EQUAL_UINT32(16u, occupied);
        TEST_ASSERT_EQUAL_INT(IRR_BUDGET_FULL,
            irr_budget_reserve(&snapshot, 17u, 1u, 100u, 90000u, 0));
        irr_operation_admission_t old = budget_request(1u);
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_DUPLICATE,
            irr_operation_store_admit(&store, &old, 5000, NULL, NULL));
    }
}

static void test_budget_atomic_admit_all_byte_cuts_sync_and_readback_failures(void)
{
    irr_operation_store_t store;
    irr_operation_budget_profile_t p = budget_profile_fixture();
    provision_budget_fixture(&store, &p, true);
    irr_operation_store_t pristine = store;
    static irr_operation_budget_projection_t saved;
    saved = *store.budget;
    uint8_t bytes[REGION];
    memcpy(bytes, g_backing, sizeof(bytes));
    irr_operation_admission_t a = budget_request(1u);
    for (unsigned cut = 0; cut < 138u; ++cut) {
        reset_media();
        memcpy(g_backing, bytes, sizeof(bytes));
        store = pristine;
        *store.budget = saved;
        if (cut < 136u) g_media.fault.tear_write_after = cut;
        else if (cut == 136u) g_media.fault.fail_sync = true;
        else g_media.fault.fail_read_off = store.journal.head;
        irr_operation_id_t id = 99u;
        irr_operation_view_t view, before;
        memset(&view, 0xA5, sizeof(view));
        before = view;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STORAGE,
            irr_operation_store_admit(&store, &a, 1000, &id, &view));
        TEST_ASSERT_EQUAL_UINT64(99u, id);
        TEST_ASSERT_EQUAL_MEMORY(&before, &view, sizeof(view));
        TEST_ASSERT_EQUAL_MEMORY(&saved, store.budget, sizeof(saved));
        TEST_ASSERT_EQUAL_UINT64(1u, store.next_id);
        TEST_ASSERT_FALSE(store.ready);
        irr_fault_reset(&g_media.fault);
        irr_operation_store_t cold;
        recover_budget_fixture(&cold, &g_budget_reopen_workspace);
        if (cut >= 136u) {
            TEST_ASSERT_TRUE(cold.ready);
            TEST_ASSERT_EQUAL_UINT64(2u, cold.next_id);
            TEST_ASSERT_EQUAL_UINT32(1u, cold.active_count);
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_DUPLICATE,
                irr_operation_store_admit(&cold, &a, 1000, &id, NULL));
            TEST_ASSERT_EQUAL_UINT64(1u, id);
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
                irr_operation_store_rebase_budget(&cold, 0));
            finish_budget(&cold, 1u, IRR_OP_OUTCOME_CANCELLED, 0u, 0);
            TEST_ASSERT_EQUAL_UINT64(99000u, irr_budget_spendable(&cold.budget->ledger));
        } else if (cut == 0u) {
            TEST_ASSERT_TRUE(cold.ready);
            TEST_ASSERT_EQUAL_UINT64(1u, cold.next_id);
        } else TEST_ASSERT_FALSE(cold.ready);
    }
}

static void test_budget_preflight_water_cap_interval_and_missing_reservation(void)
{
    for (unsigned variant = 0; variant < 4u; ++variant) {
        irr_operation_store_t store;
        irr_operation_budget_profile_t p = budget_profile_fixture();
        if (variant == 1u) p.zones[0].rolling_cap_ul = 150u;
        if (variant == 2u) p.zones[0].minimum_interval_us = 1000;
        provision_budget_fixture(&store, &p, true);
        irr_operation_admission_t a = budget_request(1u);
        if (variant == 0u) {
            a.request.requested_volume_ul = 99001u;
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_BUDGET_WATER,
                irr_operation_store_check_budget(&store, &a, 1000));
            TEST_ASSERT_EQUAL_UINT64(1u, store.next_id);
            TEST_ASSERT_EQUAL_UINT64(0u, store.budget->ledger.high_water_id);
        } else {
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
                irr_operation_store_admit(&store, &a, 1000, NULL, NULL));
            if (variant == 3u) {
                irr_budget_t original = store.budget->ledger;
                irr_operation_result_t contradictory = make_result(1u, IRR_OP_OUTCOME_CANCELLED, 2000);
                contradictory.common_meter_ul = 1u;
                TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STATE,
                    irr_operation_store_finish(&store, &contradictory, NULL));
                TEST_ASSERT_EQUAL_MEMORY(&original, &store.budget->ledger, sizeof(original));
                /* A missing live reservation cannot be disguised as dispatch. */
                for (unsigned i = 0; i < IRR_BUDGET_SLOTS; ++i)
                    if (store.budget->ledger.entries[i].id == 1u)
                        memset(&store.budget->ledger.entries[i], 0, sizeof(irr_budget_entry_t));
                uint32_t head = store.journal.head;
                TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STATE,
                    irr_operation_store_dispatch_intent(&store, 1u, IRR_OP_PHASE_OPENING, 1001, NULL));
                TEST_ASSERT_EQUAL_UINT32(head, store.journal.head);
                uint8_t terminal[45] = {3u, IRR_OP_OUTCOME_CANCELLED};
                put_test_u64(terminal + 4, 1u);
                put_test_u64(terminal + 12, 1u);
                put_test_u64(terminal + 36, 2000u);
                TEST_ASSERT_NOT_EQUAL_UINT64(0u, irr_journal_append(&store.journal,
                    IRR_JOURNAL_KIND_OP_TERMINAL, terminal, sizeof(terminal)));
                recover_budget_fixture(&store, &g_budget_workspace);
                TEST_ASSERT_FALSE(store.ready);
                TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_CORRUPT, store.status);
                continue;
            }
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
                irr_operation_store_dispatch_intent(&store, 1u, IRR_OP_PHASE_OPENING, 1001, NULL));
            finish_budget(&store, 1u, IRR_OP_OUTCOME_SUCCESS, 100u, 1002);
            a = budget_request(2u);
            irr_budget_t before = store.budget->ledger;
            TEST_ASSERT_EQUAL_INT(variant == 1u ? IRR_OPERATION_STORE_ERR_BUDGET_CAP :
                IRR_OPERATION_STORE_ERR_BUDGET_INTERVAL,
                irr_operation_store_check_budget(&store, &a, 1003));
            TEST_ASSERT_EQUAL_MEMORY(&before, &store.budget->ledger, sizeof(before));
            TEST_ASSERT_EQUAL_UINT64(2u, store.next_id);
        }
    }
}

static void test_budget_terminal_evidence_normalizes_before_commit_and_replays_exactly(void)
{
    for (unsigned variant = 0; variant < 6u; ++variant) {
        irr_operation_store_t store;
        irr_operation_budget_profile_t p = budget_profile_fixture();
        provision_budget_fixture(&store, &p, true);
        irr_operation_admission_t a = budget_request(1u);
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_admit(&store, &a, 1000, NULL, NULL));
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_dispatch_intent(&store, 1u, IRR_OP_PHASE_OPENING, 2000, NULL));
        irr_operation_result_t result = make_result(1u, IRR_OP_OUTCOME_CANCELLED, 3000);
        result.common_meter_ul = 200u;
        result.uncertain_ul = 10u;
        result.meter_qualified = true;
        result.isolation_quality = IRR_ISOLATION_HYDRAULIC;
        if (variant == 1u) result.isolation_quality = IRR_ISOLATION_ELECTRICAL;
        if (variant == 2u) result.meter_qualified = false;
        if (variant == 3u) {
            result.common_meter_ul = IRR_OPERATION_VOLUME_UNKNOWN;
            result.uncertain_ul = 250u;
        }
        if (variant == 4u) {
            result.common_meter_ul = 250u;
            result.uncertain_ul = IRR_OPERATION_VOLUME_UNKNOWN;
        }
        if (variant == 5u) result.common_meter_ul = UINT64_MAX - 1u;
        irr_operation_view_t view;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_finish(&store, &result, &view));
        TEST_ASSERT_EQUAL_INT(variant == 0u ? IRR_OP_OUTCOME_CANCELLED : IRR_OP_OUTCOME_UNCERTAIN,
            view.outcome);
        uint64_t charged = variant == 0u ? 210u : variant <= 2u ? 200u :
            variant <= 4u ? 250u : UINT64_MAX;
        TEST_ASSERT_EQUAL_UINT64(charged, store.budget->ledger.lifetime_consumed_ul);
        TEST_ASSERT_EQUAL_INT(variant != 0u, store.budget->ledger.uncertain);
        TEST_ASSERT_EQUAL_UINT64(result.common_meter_ul, view.common_meter_ul);
        irr_budget_t ledger = store.budget->ledger;
        irr_operation_store_t cold;
        recover_budget_fixture(&cold, &g_budget_reopen_workspace);
        TEST_ASSERT_TRUE(cold.ready);
        TEST_ASSERT_EQUAL_MEMORY(&ledger, &cold.budget->ledger, sizeof(ledger));
        irr_operation_store_entry_t entry;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_find_id(&cold, 1u, &entry));
        TEST_ASSERT_EQUAL_INT(view.outcome, entry.view.outcome);
        TEST_ASSERT_EQUAL_UINT64(view.common_meter_ul, entry.view.common_meter_ul);
        TEST_ASSERT_EQUAL_UINT64(view.uncertain_ul, entry.view.uncertain_ul);
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_rebase_budget(&cold, 0));
        TEST_ASSERT_EQUAL_INT(variant != 0u, cold.budget->ledger.uncertain);
        TEST_ASSERT_EQUAL_UINT64(charged, cold.budget->ledger.lifetime_consumed_ul);
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STATE,
            irr_operation_store_reconcile_tank(&cold, 100000u, 0, true));
    }
}

static void test_budget_cancel_write_ambiguity_does_not_publish_refund(void)
{
    for (unsigned fault = 0; fault < 62u; ++fault) {
        irr_operation_store_t store;
        irr_operation_budget_profile_t p = budget_profile_fixture();
        provision_budget_fixture(&store, &p, true);
        irr_operation_admission_t a = budget_request(1u);
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_admit(&store, &a, 1000, NULL, NULL));
        irr_budget_t before = store.budget->ledger;
        irr_operation_result_t result = make_result(1u, IRR_OP_OUTCOME_CANCELLED, 2000);
        if (fault < 60u) g_media.fault.tear_write_after = fault;
        else if (fault == 60u) g_media.fault.fail_sync = true;
        else g_media.fault.fail_read_off = store.journal.head;
        irr_operation_view_t view, output;
        memset(&view, 0x5A, sizeof(view));
        output = view;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STORAGE,
            irr_operation_store_finish(&store, &result, &view));
        TEST_ASSERT_FALSE(store.ready);
        TEST_ASSERT_EQUAL_MEMORY(&before, &store.budget->ledger, sizeof(before));
        TEST_ASSERT_EQUAL_MEMORY(&output, &view, sizeof(view));
        TEST_ASSERT_EQUAL_UINT64(98900u, irr_budget_spendable(&store.budget->ledger));
        irr_fault_reset(&g_media.fault);
        recover_budget_fixture(&store, &g_budget_workspace);
        if (fault > 0u && fault < 60u) {
            TEST_ASSERT_FALSE(store.ready);
            continue;
        }
        TEST_ASSERT_TRUE(store.ready);
        if (fault == 0u) {
            TEST_ASSERT_EQUAL_UINT32(1u, store.active_count);
            result.finished_us = 0;
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_BUDGET_REBASE,
                irr_operation_store_finish(&store, &result, NULL));
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_rebase_budget(&store, 0));
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_finish(&store, &result, NULL));
        } else TEST_ASSERT_EQUAL_UINT32(0u, store.active_count);
        TEST_ASSERT_EQUAL_UINT64(99000u, irr_budget_spendable(&store.budget->ledger));
        TEST_ASSERT_EQUAL_UINT64(0u, store.budget->ledger.lifetime_consumed_ul);
    }
}

static void test_budget_dispatch_faults_never_publish_intent_or_refund_committed_intent(void)
{
    for (unsigned cut = 0; cut < 35u; ++cut) {
        irr_operation_store_t store;
        irr_operation_budget_profile_t p = budget_profile_fixture();
        provision_budget_fixture(&store, &p, true);
        irr_operation_admission_t a = budget_request(1u);
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_admit(&store, &a, 1000, NULL, NULL));
        irr_budget_t before = store.budget->ledger;
        if (cut < 33u) g_media.fault.tear_write_after = cut;
        else if (cut == 33u) g_media.fault.fail_sync = true;
        else g_media.fault.fail_read_off = store.journal.head;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STORAGE,
            irr_operation_store_dispatch_intent(&store, 1u, IRR_OP_PHASE_OPENING, 2000, NULL));
        TEST_ASSERT_FALSE(store.ready);
        TEST_ASSERT_EQUAL_MEMORY(&before, &store.budget->ledger, sizeof(before));
        irr_fault_reset(&g_media.fault);
        recover_budget_fixture(&store, &g_budget_workspace);
        if (cut > 0u && cut < 33u) {
            TEST_ASSERT_FALSE(store.ready);
            continue;
        }
        TEST_ASSERT_TRUE(store.ready);
        irr_operation_store_entry_t entry;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_find_id(&store, 1u, &entry));
        TEST_ASSERT_EQUAL_INT(cut >= 33u, entry.dispatch_intent);
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_rebase_budget(&store, 0));
        irr_operation_result_t result = make_result(1u, IRR_OP_OUTCOME_CANCELLED, 0);
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_finish(&store, &result, NULL));
        if (cut >= 33u) {
            TEST_ASSERT_TRUE(store.budget->ledger.uncertain); /* unqualified is not a refund */
            TEST_ASSERT_EQUAL_UINT64(100u, store.budget->ledger.lifetime_consumed_ul);
        } else TEST_ASSERT_EQUAL_UINT64(0u, store.budget->ledger.lifetime_consumed_ul);
    }
}

static void test_budget_rebase_is_durable_before_recovery_terminals_and_never_refills(void)
{
    irr_operation_store_t store;
    irr_operation_budget_profile_t p = budget_profile_fixture();
    provision_budget_fixture(&store, &p, true);
    irr_operation_admission_t a = budget_request(1u);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&store, &a, 500000, NULL, NULL));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_dispatch_intent(&store, 1u, IRR_OP_PHASE_OPENING, 600000, NULL));
    recover_budget_fixture(&store, &g_budget_workspace);
    TEST_ASSERT_TRUE(store.ready);
    irr_operation_result_t result = make_result(1u, IRR_OP_OUTCOME_UNCERTAIN, 10);
    result.common_meter_ul = 300u;
    result.uncertain_ul = IRR_OPERATION_VOLUME_UNKNOWN;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_BUDGET_REBASE,
        irr_operation_store_finish(&store, &result, NULL));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_rebase_budget(&store, 0));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_finish(&store, &result, NULL));
    TEST_ASSERT_EQUAL_UINT64(99700u, store.budget->ledger.available_ul);
    for (unsigned boot = 0; boot < 2u; ++boot) {
        recover_budget_fixture(&store, &g_budget_workspace);
        TEST_ASSERT_TRUE(store.ready);
        TEST_ASSERT_TRUE(irr_operation_store_recovery_required(&store));
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_rebase_budget(&store, 0));
        TEST_ASSERT_EQUAL_UINT64(99700u, store.budget->ledger.available_ul);
        TEST_ASSERT_EQUAL_UINT64(300u, store.budget->ledger.lifetime_consumed_ul);
        TEST_ASSERT_TRUE(store.budget->ledger.uncertain);
        TEST_ASSERT_FALSE(store.budget->ledger.tank_known);
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_SUSPENDED,
            irr_operation_store_open_run_guard(&store, 0, NULL));
    }
    recover_budget_fixture(&store, &g_budget_workspace);
    TEST_ASSERT_TRUE(store.ready);
    irr_budget_t before = store.budget->ledger;
    store.journal.region_size = store.journal.head;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_FULL, irr_operation_store_rebase_budget(&store, 0));
    TEST_ASSERT_FALSE(store.ready);
    TEST_ASSERT_EQUAL_MEMORY(&before, &store.budget->ledger, sizeof(before));
}

static void test_budget_profile_batch_truncation_and_malformed_records_fail_closed(void)
{
    irr_operation_store_t store;
    irr_operation_budget_profile_t p = budget_profile_fixture();
    provision_budget_fixture(&store, &p, false);
    uint8_t bytes[REGION];
    memcpy(bytes, g_backing, sizeof(bytes));
    uint32_t end = store.journal.head;
    for (uint32_t cut = 32u; cut <= end; ++cut) {
        reset_media();
        memcpy(g_backing, bytes, cut);
        recover_budget_fixture(&store, &g_budget_workspace);
        if (cut == 32u || cut == end) {
            TEST_ASSERT_TRUE(store.ready);
            TEST_ASSERT_EQUAL_INT(cut == end, store.budget->configured);
            TEST_ASSERT_FALSE(store.budget->ledger.tank_known);
        } else {
            TEST_ASSERT_FALSE(store.ready);
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_CORRUPT, store.status);
        }
    }
    for (unsigned variant = 0; variant < 15u; ++variant) {
        provision_guard_fixture();
        irr_journal_t journal;
        irr_journal_init(&journal, &g_media, 0u, REGION);
        (void)irr_journal_recover(&journal);
        uint8_t tank[27] = {1u, 1u}, zone[35] = {1u, 2u}, commit[11] = {1u, 3u};
        put_test_u64(tank + 2, 7u);
        put_test_u64(tank + 10, 100000u);
        put_test_u64(tank + 18, 1000u);
        tank[26] = 1u;
        put_test_u64(zone + 2, 7u);
        put_test_u64(zone + 11, 1u);
        put_test_u64(zone + 19, 90000u);
        put_test_u64(commit + 2, 7u);
        commit[10] = 1u;
        uint8_t tank_len = sizeof(tank);
        switch (variant) {
        case 0: tank[0] = 2u; break;
        case 1: tank_len--; break;
        case 2: put_test_u64(tank + 2, 0u); break;
        case 3: put_test_u64(tank + 10, 0u); break;
        case 4: put_test_u64(tank + 18, 100001u); break;
        case 5: tank[26] = 37u; break;
        case 6: put_test_u64(zone + 19, 0u); break;
        case 7: put_test_u64(zone + 27, IRR_BUDGET_DAY_US + 1); break;
        case 8: zone[10] = 1u; break;
        case 9: put_test_u64(zone + 2, 8u); break;
        case 12: commit[10] = 0u; break;
        case 14: zone[1] = 255u; break;
        default: break;
        }
        TEST_ASSERT_NOT_EQUAL_UINT64(0u, irr_journal_append(&journal, IRR_JOURNAL_KIND_OP_BUDGET,
            tank, tank_len));
        if (variant == 11u)
            TEST_ASSERT_NOT_EQUAL_UINT64(0u, irr_journal_append(&journal,
                IRR_JOURNAL_KIND_OP_BUDGET, commit, sizeof(commit)));
        if (variant == 13u) {
            const uint8_t policy[] = {1u, 1u};
            TEST_ASSERT_NOT_EQUAL_UINT64(0u, irr_journal_append(&journal,
                IRR_JOURNAL_KIND_OP_POLICY, policy, sizeof(policy)));
        }
        TEST_ASSERT_NOT_EQUAL_UINT64(0u, irr_journal_append(&journal, IRR_JOURNAL_KIND_OP_BUDGET,
            zone, sizeof(zone)));
        if (variant == 10u)
            TEST_ASSERT_NOT_EQUAL_UINT64(0u, irr_journal_append(&journal,
                IRR_JOURNAL_KIND_OP_BUDGET, zone, sizeof(zone)));
        TEST_ASSERT_NOT_EQUAL_UINT64(0u, irr_journal_append(&journal, IRR_JOURNAL_KIND_OP_BUDGET,
            commit, sizeof(commit)));
        policy_context_t ctx = {0};
        irr_operation_store_init(&store, &g_media, 0u, REGION);
        TEST_ASSERT_TRUE(irr_operation_store_set_policy_callback(&store, test_policy_codec, &ctx));
        TEST_ASSERT_TRUE(irr_operation_store_set_budget_workspace(&store, &g_budget_workspace));
        TEST_ASSERT_TRUE(irr_operation_store_require_budget(&store, true));
        (void)irr_operation_store_recover(&store);
        TEST_ASSERT_FALSE(store.ready);
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_CORRUPT, store.status);
        TEST_ASSERT_EQUAL_UINT32(0u, ctx.applied);
    }
}

static void test_budget_v5_admission_shape_and_profile_are_strict(void)
{
    irr_operation_store_t store;
    irr_operation_budget_profile_t p = budget_profile_fixture();
    provision_budget_fixture(&store, &p, true);
    uint8_t prefix[REGION];
    memcpy(prefix, g_backing, sizeof(prefix));
    uint32_t offset = store.journal.head;
    irr_operation_admission_t a = budget_request(1u);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&store, &a, 1000, NULL, NULL));
    uint8_t original[128], len;
    TEST_ASSERT_EQUAL_UINT32(136u, irr_journal_decode(g_backing + offset, REGION - offset,
        NULL, NULL, original, &len));
    for (unsigned variant = 0; variant < 7u; ++variant) {
        reset_media();
        memcpy(g_backing, prefix, sizeof(prefix));
        irr_journal_t journal;
        irr_journal_init(&journal, &g_media, 0u, REGION);
        (void)irr_journal_recover(&journal);
        uint8_t payload[128];
        memcpy(payload, original, len);
        uint8_t n = len;
        switch (variant) {
        case 0: put_test_u64(payload + 112, 8u); break;
        case 1: put_test_u64(payload + 71, 99u); break;
        case 2: payload[120] = 1u; break;
        case 3: payload[111] = 2u; break;
        case 4: n--; break;
        case 5: payload[0] = 4u; break;
        default: put_test_u64(payload + 112, 0u); break;
        }
        TEST_ASSERT_NOT_EQUAL_UINT64(0u,
            irr_journal_append(&journal, IRR_JOURNAL_KIND_OP_ADMIT, payload, n));
        recover_budget_fixture(&store, &g_budget_workspace);
        TEST_ASSERT_FALSE(store.ready);
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_CORRUPT, store.status);
    }
}

static void test_budget_explicit_profile_limits_full_and_failed_config_inventory_barriers(void)
{
    irr_operation_budget_profile_t p = budget_profile_fixture();
    TEST_ASSERT_FALSE(irr_operation_budget_profile_valid(NULL));
    for (unsigned invalid = 0; invalid < 6u; ++invalid) {
        irr_operation_budget_profile_t bad = p;
        switch (invalid) {
        case 0: bad.id = 0u; break;
        case 1: bad.reserve_ul = bad.capacity_ul + 1u; break;
        case 2: bad.count = 37u; break;
        case 3: bad.zones[0].rolling_cap_ul = 0u; break;
        case 4: bad.zones[0].minimum_interval_us = -1; break;
        default: bad.count = 2u; bad.zones[1] = bad.zones[0]; break;
        }
        TEST_ASSERT_FALSE(irr_operation_budget_profile_valid(&bad));
    }
    irr_operation_store_t store;
    for (unsigned failure = 0; failure < 3u; ++failure) {
        provision_guard_fixture();
        recover_budget_fixture(&store, &g_budget_workspace);
        if (failure == 0u) g_media.fault.fail_sync = true;
        else if (failure == 1u) g_media.fault.fail_write_off = store.journal.head + 42u;
        else store.journal.region_size = store.journal.head + 42u;
        TEST_ASSERT_EQUAL_INT(failure == 2u ? IRR_OPERATION_STORE_ERR_FULL : IRR_OPERATION_STORE_ERR_STORAGE,
            irr_operation_store_configure_budget(&store, &p, true));
        TEST_ASSERT_FALSE(store.ready);
        TEST_ASSERT_FALSE(store.budget->configured);
        TEST_ASSERT_FALSE(store.budget->ledger.tank_known);
        irr_fault_reset(&g_media.fault);
        recover_budget_fixture(&store, &g_budget_workspace);
        if (failure == 2u) TEST_ASSERT_TRUE(store.ready);
        else TEST_ASSERT_FALSE(store.ready); /* incomplete committed batch never adopted */
    }
    provision_budget_fixture(&store, &p, false);
    g_media.fault.fail_sync = true;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STORAGE,
        irr_operation_store_reconcile_tank(&store, 50000u, 0, true));
    TEST_ASSERT_FALSE(store.budget->ledger.tank_known);
    irr_fault_reset(&g_media.fault);
    recover_budget_fixture(&store, &g_budget_workspace);
    TEST_ASSERT_TRUE(store.ready);
    TEST_ASSERT_EQUAL_UINT64(50000u, store.budget->ledger.available_ul);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_rebase_budget(&store, 0));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STATE,
        irr_operation_store_reconcile_tank(&store, 100000u, 0, true));

    p.count = IRR_OPERATION_BUDGET_MAX_ZONES;
    for (unsigned i = 0; i < p.count; ++i) {
        p.zones[i].zone_id = i + 1u;
        p.zones[i].rolling_cap_ul = 5000u;
    }
    TEST_ASSERT_TRUE(irr_operation_budget_profile_valid(&p));
    provision_budget_fixture(&store, &p, true);
    irr_operation_budget_profile_t recovered;
    TEST_ASSERT_TRUE(irr_operation_store_budget_profile(&store, &recovered));
    TEST_ASSERT_EQUAL_UINT8(36u, recovered.count);
    TEST_ASSERT_EQUAL_UINT64(36u, recovered.zones[35].zone_id);
    irr_operation_admission_t a = budget_request(1u);
    store.journal.region_size = store.journal.head;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_FULL,
        irr_operation_store_admit(&store, &a, 1000, NULL, NULL));
    TEST_ASSERT_FALSE(store.ready);
    TEST_ASSERT_EQUAL_UINT64(0u, store.budget->ledger.high_water_id);
}

static void test_budget_unknown_and_known_empty_inventory_are_distinct(void)
{
    provision_guard_fixture();
    irr_operation_store_t store;
    irr_operation_budget_profile_t p = budget_profile_fixture();
    irr_operation_store_init(&store, &g_media, 0u, REGION);
    TEST_ASSERT_TRUE(irr_operation_store_set_budget_workspace(&store, &g_budget_workspace));
    TEST_ASSERT_TRUE(irr_operation_store_require_identity(&store, &identity_a));
    TEST_ASSERT_TRUE(irr_operation_store_require_budget(&store, true));
    (void)irr_operation_store_recover(&store); /* isolate accounting from ownership guard */
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_configure_budget(&store, &p, true));
    irr_operation_admission_t a = budget_request(1u);
    uint32_t head = store.journal.head;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_BUDGET_UNKNOWN,
        irr_operation_store_check_budget(&store, &a, 1000));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_BUDGET_UNKNOWN,
        irr_operation_store_admit(&store, &a, 1000, NULL, NULL));
    TEST_ASSERT_EQUAL_UINT32(head, store.journal.head);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_reconcile_tank(&store, 0u, 0, true));
    TEST_ASSERT_TRUE(store.budget->ledger.tank_known);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_BUDGET_WATER,
        irr_operation_store_check_budget(&store, &a, 1000));
    TEST_ASSERT_EQUAL_UINT64(1u, store.next_id);
}

static void test_budget_event_codec_rejects_inventory_reset_and_invalid_epochs(void)
{
    for (unsigned variant = 0; variant < 6u; ++variant) {
        irr_operation_store_t store;
        irr_operation_budget_profile_t profile = budget_profile_fixture();
        provision_budget_fixture(&store, &profile, true);
        uint8_t payload[26] = {1u, 5u};
        put_test_u64(payload + 2, profile.id);
        uint8_t len = 18u;
        if (variant == 0u) {
            payload[1] = 4u; len = 26u; /* cannot repeat initial inventory or refill */
            put_test_u64(payload + 10, profile.capacity_ul);
        } else if (variant == 1u) put_test_u64(payload + 10, UINT64_MAX);
        else if (variant == 2u) put_test_u64(payload + 10, IRR_TIME_NEVER);
        else if (variant == 3u) put_test_u64(payload + 2, profile.id + 1u);
        else if (variant == 4u) payload[1] = 255u;
        else len = 17u;
        TEST_ASSERT_NOT_EQUAL_UINT64(0u,
            irr_journal_append(&store.journal, IRR_JOURNAL_KIND_OP_BUDGET, payload, len));
        recover_budget_fixture(&store, &g_budget_workspace);
        TEST_ASSERT_FALSE(store.ready);
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_CORRUPT, store.status);
    }
}

static irr_operation_store_open_t clean_open_request(irr_time_us now)
{
    irr_operation_store_open_t o = {0};
    o.explicit_enable_intent = true;
    o.config_revision = 3u;
    o.budget_profile_id = 7u;
    o.now_us = now;
    memset(o.config_digest, 0x31, sizeof(o.config_digest));
    return o;
}

static irr_operation_store_close_t clean_close_evidence(const irr_operation_store_t *store,
    irr_time_us now)
{
    irr_operation_store_close_t c = {0};
    c.desired_enable_on_restart = true;
    c.quiescence_basis = IRR_OPERATION_STORE_QUIESCENCE_STOP_FLOW;
    c.run_token = store->run_guard_id;
    c.operation_id_highwater = store->next_id - 1u;
    c.config_revision = 3u;
    c.budget_profile_id = 7u;
    c.now_us = now;
    c.quiescence_generation = 4u;
    memset(c.config_digest, 0x31, sizeof(c.config_digest));
    memset(c.policy_digest, 0x52, sizeof(c.policy_digest));
    return c;
}

static void provision_v2_fixture(irr_operation_store_t *store)
{
    irr_operation_budget_profile_t profile = budget_profile_fixture();
    provision_budget_fixture(store, &profile, false);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_reconcile_tank(store, profile.capacity_ul, 0, true));
    irr_operation_store_open_t o = clean_open_request(100);
    uint64_t token = 99u;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_open_next_run(store, &o, &token));
    TEST_ASSERT_EQUAL_UINT64(1u, token);
    TEST_ASSERT_NOT_EQUAL_UINT64(store->journal.next_seq - 1u, token);
}

static void test_clean_three_cycles_preserve_keys_ids_and_cold_nonownership(void)
{
    irr_operation_store_t store;
    provision_v2_fixture(&store);
    for (unsigned cycle = 1u; cycle <= 3u; ++cycle) {
        irr_operation_admission_t a = budget_request(cycle);
        irr_operation_id_t id;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_admit(&store, &a, 1000, &id, NULL));
        TEST_ASSERT_EQUAL_UINT64(cycle, id);
        finish_budget(&store, id, IRR_OP_OUTCOME_CANCELLED, 0u, 2000);
        irr_operation_store_close_t c = clean_close_evidence(&store, 3000);
        c.policy_count = cycle;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_close_run(&store, &c));
        irr_operation_store_run_state_t summary;
        TEST_ASSERT_TRUE(irr_operation_store_run_state(&store, &summary));
        TEST_ASSERT_TRUE(summary.closed);
        TEST_ASSERT_FALSE(summary.owned);
        TEST_ASSERT_EQUAL_UINT64(cycle, summary.run_token_highwater);
        TEST_ASSERT_EQUAL_UINT32(cycle, summary.close.policy_count);
        TEST_ASSERT_EQUAL_MEMORY(c.policy_digest, summary.close.policy_digest, 32u);
        uint32_t head = store.journal.head;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_SUSPENDED,
            irr_operation_store_close_run(&store, &c));
        TEST_ASSERT_EQUAL_UINT32(head, store.journal.head);
        recover_budget_fixture(&store, &g_budget_workspace);
        TEST_ASSERT_TRUE(store.ready);
        TEST_ASSERT_TRUE(store.budget->rebase_required);
        TEST_ASSERT_FALSE(store.run_guard_owned);
        TEST_ASSERT_TRUE(irr_operation_store_control_suspended(&store));
        irr_operation_store_entry_t found;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_find_key(&store, &a.request.client_key, &found));
        TEST_ASSERT_EQUAL_UINT64(id, found.view.id);
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_find_id(&store, id, &found));
        TEST_ASSERT_EQUAL_UINT64(cycle + 1u, store.next_id);
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_SUSPENDED,
            irr_operation_store_rebase_budget(&store, 100));
        TEST_ASSERT_EQUAL_UINT32(head, store.journal.head);
        irr_operation_store_open_t o = clean_open_request(100);
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_open_next_run(&store, &o, NULL));
        TEST_ASSERT_EQUAL_UINT64(cycle + 1u, store.run_guard_id);
        TEST_ASSERT_FALSE(store.budget->rebase_required);
        TEST_ASSERT_TRUE(store.run_guard_owned);
        TEST_ASSERT_EQUAL_UINT64(100000u, store.budget->ledger.available_ul);
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STATE,
            irr_operation_store_open_next_run(&store, &o, NULL));
    }
    recover_budget_fixture(&store, &g_budget_workspace);
    TEST_ASSERT_TRUE(store.ready);
    TEST_ASSERT_FALSE(store.run_guard_owned);
    TEST_ASSERT_FALSE(store.run_state.closed);
    TEST_ASSERT_EQUAL_UINT64(4u, store.run_guard_id);
}

static void test_clean_legacy_first_then_v2_and_cold_legacy_cannot_open(void)
{
    irr_operation_store_t store;
    irr_operation_budget_profile_t p = budget_profile_fixture();
    provision_budget_fixture(&store, &p, true);
    uint64_t legacy = store.run_guard_id;
    irr_operation_store_close_t c = clean_close_evidence(&store, 100);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_close_run(&store, &c));
    recover_budget_fixture(&store, &g_budget_workspace);
    irr_operation_store_open_t o = clean_open_request(0);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_open_next_run(&store, &o, NULL));
    TEST_ASSERT_EQUAL_UINT64(legacy + 1u, store.run_guard_id);
    TEST_ASSERT_EQUAL_UINT8(2u, store.run_state.guard_version);
    provision_budget_fixture(&store, &p, true);
    recover_budget_fixture(&store, &g_budget_workspace);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STATE,
        irr_operation_store_open_next_run(&store, &o, NULL));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_SUSPENDED,
        irr_operation_store_open_run_guard(&store, 0, NULL));
}

static void test_clean_close_rejects_work_unknowns_and_mismatched_proofs(void)
{
    for (unsigned variant = 0; variant < 15u; ++variant) {
        irr_operation_store_t store;
        provision_v2_fixture(&store);
        irr_operation_store_close_t c = clean_close_evidence(&store, 3000);
        if (variant == 0u) ++c.run_token;
        else if (variant == 1u) ++c.operation_id_highwater;
        else if (variant == 2u) ++c.config_revision;
        else if (variant == 3u) ++c.budget_profile_id;
        else if (variant == 4u) c.quiescence_basis = 0u;
        else if (variant == 5u) c.quiescence_generation = 0u;
        else if (variant == 6u) memset(c.config_digest, 0, 32u);
        else if (variant == 7u) memset(c.policy_digest, 0, 32u);
        else if (variant == 8u) c.now_us = 99;
        else if (variant == 9u) store.budget->ledger.tank_known = false;
        else if (variant == 10u) store.budget->ledger.uncertain = true;
        else if (variant == 11u) store.recovery_latched = true;
        else if (variant == 12u) {
            store.budget->ledger.entries[0].id = 1u;
            store.budget->ledger.entries[0].terminal = false;
        } else if (variant == 13u) {
            irr_operation_admission_t a = budget_request(1u);
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
                irr_operation_store_admit(&store, &a, 1000, NULL, NULL));
            c.operation_id_highwater = 1u;
        } else c.config_digest[0] ^= 1u;
        uint32_t head = store.journal.head;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STATE,
            irr_operation_store_close_run(&store, &c));
        TEST_ASSERT_EQUAL_UINT32(head, store.journal.head);
        TEST_ASSERT_FALSE(store.run_state.closed);
    }
}

static void test_clean_close_open_every_cut_sync_and_readback_fences(void)
{
    for (unsigned opening = 0; opening < 2u; ++opening) {
        irr_operation_store_t store;
        provision_v2_fixture(&store);
        irr_operation_store_close_t c = clean_close_evidence(&store, 1000);
        if (opening) TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_close_run(&store, &c));
        irr_operation_store_t pristine = store;
        static irr_operation_budget_projection_t saved;
        saved = *store.budget;
        uint8_t bytes[REGION];
        memcpy(bytes, g_backing, sizeof(bytes));
        unsigned size = opening ? 91u : 135u;
        for (unsigned cut = 0; cut < size + 2u; ++cut) {
            reset_media();
            memcpy(g_backing, bytes, sizeof(bytes));
            store = pristine;
            *store.budget = saved;
            if (cut < size) g_media.fault.tear_write_after = cut;
            else if (cut == size) g_media.fault.fail_sync = true;
            else g_media.fault.fail_read_off = store.journal.head;
            irr_operation_store_open_t o = clean_open_request(0);
            uint64_t token = 99u;
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STORAGE, opening ?
                irr_operation_store_open_next_run(&store, &o, &token) :
                irr_operation_store_close_run(&store, &c));
            TEST_ASSERT_EQUAL_UINT64(99u, token);
            TEST_ASSERT_FALSE(store.ready);
            TEST_ASSERT_FALSE(store.run_guard_owned);
            TEST_ASSERT_TRUE(store.run_guard_revoked);
            TEST_ASSERT_EQUAL_MEMORY(&saved, store.budget, sizeof(saved));
            irr_fault_reset(&g_media.fault);
            irr_operation_store_t cold;
            recover_budget_fixture(&cold, &g_budget_reopen_workspace);
            TEST_ASSERT_FALSE(cold.run_guard_owned);
            if (cut == 0u || cut >= size) {
                TEST_ASSERT_TRUE(cold.ready);
                TEST_ASSERT_EQUAL_UINT64(opening && cut >= size ? 2u : 1u, cold.run_guard_id);
                TEST_ASSERT_EQUAL_INT(opening ? cut == 0u : cut >= size, cold.run_state.closed);
            } else TEST_ASSERT_FALSE(cold.ready);
        }
    }
}

static void test_clean_closed_revoke_is_durable_and_never_rebases_or_reopens(void)
{
    irr_operation_store_t store;
    provision_v2_fixture(&store);
    irr_operation_store_close_t c = clean_close_evidence(&store, 1000);
    c.desired_enable_on_restart = false;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_close_run(&store, &c));
    recover_budget_fixture(&store, &g_budget_workspace);
    irr_operation_budget_projection_t before = *store.budget;
    uint32_t head = store.journal.head;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_suspend_run_durable(&store, 0));
    TEST_ASSERT_EQUAL_UINT32(head + 32u, store.journal.head);
    TEST_ASSERT_EQUAL_MEMORY(&before, store.budget, sizeof(before));
    TEST_ASSERT_TRUE(store.run_state.closed);
    recover_budget_fixture(&store, &g_budget_workspace);
    TEST_ASSERT_TRUE(store.ready);
    TEST_ASSERT_TRUE(store.run_state.revoked);
    TEST_ASSERT_TRUE(store.run_state.closed);
    TEST_ASSERT_FALSE(store.run_guard_owned);
    irr_operation_store_open_t o = clean_open_request(0);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STATE,
        irr_operation_store_open_next_run(&store, &o, NULL));
    head = store.journal.head;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_suspend_run_durable(&store, 1));
    TEST_ASSERT_EQUAL_UINT32(head, store.journal.head);
}

static void test_idle_recover_is_distinct_durable_idempotent_and_never_owns(void)
{
    irr_operation_store_t store;
    provision_v2_fixture(&store);
    irr_operation_store_close_t c = clean_close_evidence(&store, 0); /* New boot clock. */
    c.desired_enable_on_restart = false;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_SUSPENDED,
        irr_operation_store_recover_run(&store, &c));
    recover_budget_fixture(&store, &g_budget_workspace);
    irr_budget_t before = store.budget->ledger;
    uint32_t head = store.journal.head;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_recover_run(&store, &c));
    TEST_ASSERT_EQUAL_UINT8(IRR_JOURNAL_KIND_RUN_RECOVER,
        g_backing[head + IRR_JOURNAL_HEADER_SIZE - 2u]);
    TEST_ASSERT_EQUAL_UINT8(IRR_OPERATION_STORE_RECOVER_VERSION,
        g_backing[head + IRR_JOURNAL_HEADER_SIZE]);
    TEST_ASSERT_EQUAL_UINT8(2, g_backing[head + IRR_JOURNAL_HEADER_SIZE + 3u]);
    TEST_ASSERT_TRUE(store.run_state.recovered);
    TEST_ASSERT_TRUE(store.run_state.closed);
    TEST_ASSERT_FALSE(store.run_guard_owned);
    TEST_ASSERT_TRUE(irr_operation_store_control_suspended(&store));
    TEST_ASSERT_FALSE(store.run_state.close.desired_enable_on_restart);
    TEST_ASSERT_EQUAL_MEMORY(&before, &store.budget->ledger, sizeof(before));
    head = store.journal.head;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_recover_run(&store, &c));
    TEST_ASSERT_EQUAL_UINT32(head, store.journal.head);
    recover_budget_fixture(&store, &g_budget_workspace);
    TEST_ASSERT_TRUE(store.ready);
    TEST_ASSERT_TRUE(store.run_state.recovered);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_recover_run(&store, &c));
    ++c.quiescence_generation;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STATE, irr_operation_store_recover_run(&store, &c));
    TEST_ASSERT_EQUAL_UINT32(head, store.journal.head);
    irr_operation_store_open_t o = clean_open_request(0);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_open_next_run(&store, &o, NULL));
    TEST_ASSERT_TRUE(store.run_guard_owned);
    TEST_ASSERT_FALSE(store.run_state.recovered);
    TEST_ASSERT_EQUAL_UINT64(2, store.run_guard_id);
}

static void test_idle_recover_rejects_bad_binding_uncertainty_and_revocation(void)
{
    for (unsigned variant = 0; variant < 13; ++variant) {
        irr_operation_store_t store;
        provision_v2_fixture(&store);
        recover_budget_fixture(&store, &g_budget_workspace);
        irr_operation_store_close_t c = clean_close_evidence(&store, 0);
        c.desired_enable_on_restart = false;
        if (variant == 0) ++c.run_token;
        else if (variant == 1) ++c.operation_id_highwater;
        else if (variant == 2) ++c.config_revision;
        else if (variant == 3) c.config_digest[0] ^= 1;
        else if (variant == 4) ++c.budget_profile_id;
        else if (variant == 5) store.recovery_latched = true;
        else if (variant == 6) store.budget->ledger.uncertain = true;
        else if (variant == 7) store.budget->ledger.tank_known = false;
        else if (variant == 8) store.active_count = 1;
        else if (variant == 9) store.run_state.guard_version = 1;
        else if (variant == 10) {
            store.budget->ledger.entries[0].id = 1;
            store.budget->ledger.entries[0].terminal = false;
        } else if (variant == 11) store.run_state.revoked = true;
        else store.run_guard_revoked = true;
        uint32_t head = store.journal.head;
        TEST_ASSERT_NOT_EQUAL(IRR_OPERATION_STORE_OK, irr_operation_store_recover_run(&store, &c));
        TEST_ASSERT_EQUAL_UINT32(head, store.journal.head);
        TEST_ASSERT_FALSE(store.run_state.closed);
        TEST_ASSERT_FALSE(store.run_guard_owned);
    }
}

static void test_idle_recover_every_write_cut_sync_and_readback_fences(void)
{
    irr_operation_store_t store;
    provision_v2_fixture(&store);
    recover_budget_fixture(&store, &g_budget_workspace);
    irr_operation_store_close_t c = clean_close_evidence(&store, 0);
    c.desired_enable_on_restart = false;
    irr_operation_store_t pristine = store;
    irr_operation_budget_projection_t saved = *store.budget;
    uint8_t bytes[REGION];
    memcpy(bytes, g_backing, sizeof(bytes));
    for (unsigned cut = 0; cut < 137; ++cut) {
        reset_media();
        memcpy(g_backing, bytes, sizeof(bytes));
        store = pristine;
        *store.budget = saved;
        if (cut < 135) g_media.fault.tear_write_after = cut;
        else if (cut == 135) g_media.fault.fail_sync = true;
        else g_media.fault.fail_read_off = store.journal.head;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STORAGE, irr_operation_store_recover_run(&store, &c));
        TEST_ASSERT_FALSE(store.ready);
        TEST_ASSERT_FALSE(store.run_guard_owned);
        TEST_ASSERT_EQUAL_MEMORY(&saved, store.budget, sizeof(saved));
        irr_fault_reset(&g_media.fault);
        irr_operation_store_t cold;
        recover_budget_fixture(&cold, &g_budget_reopen_workspace);
        TEST_ASSERT_FALSE(cold.run_guard_owned);
        if (cut == 0 || cut >= 135) {
            TEST_ASSERT_TRUE(cold.ready);
            TEST_ASSERT_EQUAL_INT(cut >= 135, cold.run_state.recovered);
            TEST_ASSERT_EQUAL_INT(cut >= 135, cold.run_state.closed);
            if (cut >= 135) {
                uint32_t head = cold.journal.head;
                TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_recover_run(&cold, &c));
                TEST_ASSERT_EQUAL_UINT32(head, cold.journal.head);
            }
        } else TEST_ASSERT_FALSE(cold.ready);
    }
}

static bool bootstrap_codec(void *ctx, const uint8_t *p, uint8_t len, bool apply)
{
    (void)ctx; (void)apply;
    return len == 98u && p[0] == 2u && p[97] == 0u;
}

static void recover_bootstrap(irr_operation_store_t *s)
{
    irr_operation_store_init(s, &g_media, 0, REGION);
    TEST_ASSERT_TRUE(irr_operation_store_require_identity(s, &identity_a));
    TEST_ASSERT_TRUE(irr_operation_store_require_run_guard(s));
    TEST_ASSERT_TRUE(irr_operation_store_set_policy_callback(s, bootstrap_codec, NULL));
    (void)irr_operation_store_recover(s);
}

static void test_bootstrap_policy_only_known_pristine_prefixes_and_every_write_cut(void)
{
    for (unsigned bad = 0; bad < 6; ++bad) {
        provision_guard_fixture();
        irr_operation_store_t s; recover_bootstrap(&s);
        uint8_t p[98] = {2u}; put_test_u64(p + 2, 1);
        if (bad == 0) p[1] = 4; /* evaluated */
        if (bad == 1) p[10] = 1; /* claim */
        if (bad == 2) p[34] = 1; /* missed */
        if (bad == 3) p[38] = 1; /* reserved */
        if (bad == 4) p[62] = 1; /* campaign state */
        if (bad == 5) p[0] = 3; /* unknown version */
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_SUSPENDED,
            irr_operation_store_append_policy(&s, p, sizeof(p)));
        TEST_ASSERT_NOT_EQUAL_UINT64(0,
            irr_journal_append(&s.journal, IRR_JOURNAL_KIND_OP_POLICY, p, sizeof(p)));
        recover_bootstrap(&s);
        TEST_ASSERT_FALSE(s.ready);
    }
    provision_guard_fixture();
    irr_operation_store_t s; recover_bootstrap(&s);
    irr_operation_store_t saved = s;
    uint8_t bytes[REGION]; memcpy(bytes, g_backing, sizeof(bytes));
    for (unsigned cut = 0; cut < 115; ++cut) {
        reset_media(); memcpy(g_backing, bytes, sizeof(bytes)); s = saved;
        uint8_t p[98] = {2u}; put_test_u64(p + 2, 1);
        if (cut < 113) g_media.fault.tear_write_after = cut;
        else if (cut == 113) g_media.fault.fail_sync = true;
        else g_media.fault.fail_read_off = s.journal.head;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STORAGE,
            irr_operation_store_append_policy(&s, p, sizeof(p)));
        TEST_ASSERT_FALSE(s.ready);
        irr_fault_reset(&g_media.fault);
        recover_bootstrap(&s);
        TEST_ASSERT_FALSE(s.run_guard_owned);
        if (cut != 0 && cut < 113) { TEST_ASSERT_FALSE(s.ready); continue; }
        TEST_ASSERT_TRUE(s.ready);
        TEST_ASSERT_TRUE(s.bootstrap_only);
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_append_policy(&s, p, sizeof(p)));
        irr_operation_store_open_t open = clean_open_request(0); open.budget_profile_id = 0;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_open_next_run(&s, &open, NULL));
        recover_bootstrap(&s);
        TEST_ASSERT_TRUE(s.ready);
        TEST_ASSERT_FALSE(s.run_guard_owned);
    }
}

static void test_config_rebind_exact_old_new_selection_and_every_write_cut(void)
{
    uint8_t target[32]; memset(target, 0x61, sizeof(target));
    for (unsigned phase = 0; phase < 2; ++phase) {
        reset_media();
        irr_operation_store_t store;
        provision_v2_fixture(&store);
        if (phase != 0) TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_prepare_rebind(&store, 4, target));
        irr_operation_store_t saved = store;
        irr_operation_budget_projection_t budget = *store.budget;
        uint8_t bytes[REGION]; memcpy(bytes, g_backing, sizeof(bytes));
        const unsigned frame = phase == 0 ? 112 : 25;
        for (unsigned cut = 0; cut < frame + 2; ++cut) {
            reset_media(); memcpy(g_backing, bytes, sizeof(bytes));
            store = saved; *store.budget = budget;
            if (cut < frame) g_media.fault.tear_write_after = cut;
            else if (cut == frame) g_media.fault.fail_sync = true;
            else g_media.fault.fail_read_off = store.journal.head;
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STORAGE, phase == 0 ?
                irr_operation_store_prepare_rebind(&store, 4, target) :
                irr_operation_store_resolve_rebind(&store, 4, target));
            TEST_ASSERT_FALSE(store.ready);
            TEST_ASSERT_FALSE(store.run_guard_owned);
            irr_fault_reset(&g_media.fault);
            irr_operation_store_t cold;
            recover_budget_fixture(&cold, &g_budget_reopen_workspace);
            TEST_ASSERT_FALSE(cold.run_guard_owned);
            if (cut > 0 && cut < frame) { TEST_ASSERT_FALSE(cold.ready); continue; }
            TEST_ASSERT_TRUE(cold.ready);
            if (phase == 0 && cut == 0) continue;
            if (phase == 1 && cut >= frame) {
                TEST_ASSERT_FALSE(cold.run_state.rebind_pending);
                TEST_ASSERT_EQUAL_UINT64(4, cold.run_state.config_revision);
                continue;
            }
            TEST_ASSERT_TRUE(cold.run_state.rebind_pending);
            TEST_ASSERT_TRUE(irr_operation_store_control_suspended(&cold));
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STATE,
                irr_operation_store_resolve_rebind(&cold, 5, target));
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STATE,
                irr_operation_store_resolve_rebind(&cold, 3, target));
            irr_operation_store_close_t close = clean_close_evidence(&cold, 100);
            close.desired_enable_on_restart = false;
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STATE,
                irr_operation_store_recover_run(&cold, &close));
            uint8_t original[32]; memset(original, 0x31, 32);
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
                irr_operation_store_resolve_rebind(&cold, cut & 1 ? 3 : 4,
                    cut & 1 ? original : target));
            TEST_ASSERT_FALSE(cold.run_guard_owned);
            TEST_ASSERT_FALSE(cold.run_state.rebind_pending);
            TEST_ASSERT_EQUAL_UINT64(cut & 1 ? 3 : 4, cold.run_state.config_revision);
        }
    }
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_bootstrap_policy_only_known_pristine_prefixes_and_every_write_cut);
    RUN_TEST(test_config_rebind_exact_old_new_selection_and_every_write_cut);
    RUN_TEST(test_idle_recover_is_distinct_durable_idempotent_and_never_owns);
    RUN_TEST(test_idle_recover_rejects_bad_binding_uncertainty_and_revocation);
    RUN_TEST(test_idle_recover_every_write_cut_sync_and_readback_fences);
    RUN_TEST(test_clean_three_cycles_preserve_keys_ids_and_cold_nonownership);
    RUN_TEST(test_clean_legacy_first_then_v2_and_cold_legacy_cannot_open);
    RUN_TEST(test_clean_close_rejects_work_unknowns_and_mismatched_proofs);
    RUN_TEST(test_clean_close_open_every_cut_sync_and_readback_fences);
    RUN_TEST(test_clean_closed_revoke_is_durable_and_never_rebases_or_reopens);
    RUN_TEST(test_budget_unknown_and_known_empty_inventory_are_distinct);
    RUN_TEST(test_budget_event_codec_rejects_inventory_reset_and_invalid_epochs);
    RUN_TEST(test_budget_dispatch_faults_never_publish_intent_or_refund_committed_intent);
    RUN_TEST(test_budget_profile_batch_truncation_and_malformed_records_fail_closed);
    RUN_TEST(test_budget_v5_admission_shape_and_profile_are_strict);
    RUN_TEST(test_budget_explicit_profile_limits_full_and_failed_config_inventory_barriers);
    RUN_TEST(test_budget_preflight_water_cap_interval_and_missing_reservation);
    RUN_TEST(test_budget_terminal_evidence_normalizes_before_commit_and_replays_exactly);
    RUN_TEST(test_budget_cancel_write_ambiguity_does_not_publish_refund);
    RUN_TEST(test_budget_rebase_is_durable_before_recovery_terminals_and_never_refills);
    RUN_TEST(test_atomic_budget_admit_dispatch_settlement_and_duplicates);
    RUN_TEST(test_budget_configuration_unknown_inventory_freeze_and_legacy_refusal);
    RUN_TEST(test_budget_sixteen_debits_outlive_eight_results_and_cold_rebase);
    RUN_TEST(test_budget_atomic_admit_all_byte_cuts_sync_and_readback_failures);
    RUN_TEST(test_find_id_retains_unkeyed_evicted_history_and_suspended_reads);
    RUN_TEST(test_find_id_absent_and_invalid_arguments_preserve_output);
    RUN_TEST(test_find_id_validates_all_history_and_fences_failures);
    RUN_TEST(test_policy_single_writer_validation_replay_and_key_scan);
    RUN_TEST(test_policy_ambiguous_append_and_malformed_record_fail_closed);
    RUN_TEST(test_recovered_highwater_never_reused_and_duplicate_remains_readable);
    RUN_TEST(test_keyed_retry_lifecycle_and_byte_only_restart);
    RUN_TEST(test_key_conflicts_and_error_outputs_unchanged);
    RUN_TEST(test_keyed_terminals_outlive_eight_slot_eviction);
    RUN_TEST(test_keyed_schema_reserved_bits_and_legacy_formats);
    RUN_TEST(test_keyed_ambiguity_torn_and_sync_failure);
    RUN_TEST(test_keyed_full_exhaustion_and_lookup_read_failure);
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
