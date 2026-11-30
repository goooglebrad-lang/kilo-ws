#include "unity.h"
#include "shared/data/operation_query.h"
#include <string.h>

static irr_operation_store_t store;
void setUp(void) {
    memset(&store, 0, sizeof(store));
    store.ready = store.journal.ready = store.identity_required = store.identity_seen = true;
    store.expected_identity.bytes[0] = 1;
    store.journal.next_seq = 10;
    store.next_id = 20;
}
void tearDown(void) {}
static void entries(unsigned count) {
    for (unsigned i = 0; i < count; ++i) {
        store.entries[i].view.id = i + 1;
        store.entries[i].view.zone_id = 7;
        store.entries[i].view.common_meter_ul = IRR_OPERATION_VOLUME_UNKNOWN;
    }
}
static void empty_and_unavailable(void) {
    irr_operation_page_t page;
    TEST_ASSERT_EQUAL_INT(0, irr_operation_query_page(&store, 0, NULL, &page));
    TEST_ASSERT_EQUAL_UINT(0, page.total);
    TEST_ASSERT_FALSE(page.has_more);
    store.ready = false;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_NOT_RECOVERED,
        irr_operation_query_page(&store, 0, NULL, &page));
    TEST_ASSERT_EQUAL_UINT(0, page.count);
    store.ready = true; store.identity_seen = false;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_IDENTITY,
        irr_operation_query_page(&store, 0, NULL, &page));
}
static void pages_are_descending_bounded_and_pure(void) {
    entries(7);
    store.entries[1].view.id = UINT64_MAX;
    irr_operation_store_t before = store;
    irr_operation_page_t page, next;
    TEST_ASSERT_EQUAL_INT(0, irr_operation_query_page(&store, 0, NULL, &page));
    TEST_ASSERT_EQUAL_UINT(4, page.count);
    TEST_ASSERT_EQUAL_UINT64(UINT64_MAX, page.entries[0].id);
    TEST_ASSERT_EQUAL_UINT64(7, page.entries[1].id);
    TEST_ASSERT_TRUE(page.has_more);
    TEST_ASSERT_EQUAL_INT(0, irr_operation_query_page(&store, 4, page.generation, &next));
    TEST_ASSERT_EQUAL_UINT(3, next.count);
    TEST_ASSERT_EQUAL_UINT64(1, next.entries[2].id);
    TEST_ASSERT_FALSE(next.has_more);
    TEST_ASSERT_EQUAL_MEMORY(&before, &store, sizeof(store));
    TEST_ASSERT_EQUAL_INT(0, irr_operation_query_page(&store, 7, page.generation, &next));
    TEST_ASSERT_EQUAL_UINT(0, next.count);
}
static void any_projection_change_invalidates_continuation(void) {
    entries(7);
    irr_operation_page_t page, next;
    TEST_ASSERT_EQUAL_INT(0, irr_operation_query_page(&store, 0, NULL, &page));
    store.entries[0].view.phase = IRR_OP_PHASE_TERMINAL;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_CONFLICT,
        irr_operation_query_page(&store, 4, page.generation, &next));
    TEST_ASSERT_EQUAL_UINT(0, next.count);
    store.entries[0].view.phase = 0;
    ++store.journal.head;
    ++store.journal.next_seq;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_query_page(&store, 4, page.generation, &next));
    store.expected_identity.bytes[0] = 2;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_CONFLICT,
        irr_operation_query_page(&store, 4, page.generation, &next));
}
static void shrinking_window_reports_conflict_before_offset_error(void) {
    entries(7);
    irr_operation_page_t page, next;
    TEST_ASSERT_EQUAL_INT(0, irr_operation_query_page(&store, 0, NULL, &page));
    for (unsigned i = 2; i < 7; ++i) store.entries[i].view.id = 0;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_CONFLICT,
        irr_operation_query_page(&store, 4, page.generation, &next));
}
static void full_capacity_in_place_pagination_is_bounded(void) {
    entries(IRR_OPERATION_STORE_SLOTS);
    irr_operation_page_t page;
    TEST_ASSERT_EQUAL_INT(0, irr_operation_query_page(&store, 0, NULL, &page));
    unsigned seen = page.count;
    while (page.has_more) {
        uint16_t offset = (uint16_t)(page.offset + page.count);
        TEST_ASSERT_EQUAL_INT(0, irr_operation_query_page(&store, offset, page.generation, &page));
        TEST_ASSERT_TRUE(page.count > 0 && page.count <= IRR_OPERATION_PAGE_SIZE);
        seen += page.count;
    }
    TEST_ASSERT_EQUAL_UINT(IRR_OPERATION_STORE_SLOTS, seen);
    TEST_ASSERT_EQUAL_UINT64(1, page.entries[page.count - 1].id);
}
static void invalid_and_duplicate_inputs_are_refused(void) {
    entries(2);
    irr_operation_page_t page;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_ARGUMENT,
        irr_operation_query_page(&store, 1, NULL, &page));
    TEST_ASSERT_EQUAL_INT(0, irr_operation_query_page(&store, 0, NULL, &page));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_ARGUMENT,
        irr_operation_query_page(&store, 3, page.generation, &page));
    store.entries[1].view.id = 1;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_CORRUPT,
        irr_operation_query_page(&store, 0, NULL, &page));
}
int main(void) {
    UNITY_BEGIN();
    RUN_TEST(empty_and_unavailable);
    RUN_TEST(pages_are_descending_bounded_and_pure);
    RUN_TEST(any_projection_change_invalidates_continuation);
    RUN_TEST(shrinking_window_reports_conflict_before_offset_error);
    RUN_TEST(full_capacity_in_place_pagination_is_bounded);
    RUN_TEST(invalid_and_duplicate_inputs_are_refused);
    return UNITY_END();
}
