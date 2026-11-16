// Requirements: WC-T-003
#include "unity.h"
#include "shared/control/budget.h"

#include <string.h>

static irr_budget_t budget;

void setUp(void)
{
    TEST_ASSERT_TRUE(irr_budget_init(&budget, 10000u, 1000u));
}
void tearDown(void) {}

static void fill(void)
{
    TEST_ASSERT_EQUAL(IRR_BUDGET_OK, irr_budget_reconcile_tank(&budget, 10000u));
}

static void reserve(irr_operation_id_t id, irr_zone_id_t zone, uint64_t amount)
{
    TEST_ASSERT_EQUAL(IRR_BUDGET_OK,
        irr_budget_reserve(&budget, id, zone, amount, 8000u, 0));
}

static void settle(irr_operation_id_t id, uint64_t measured, uint64_t uncertainty)
{
    TEST_ASSERT_EQUAL(IRR_BUDGET_OK, irr_budget_dispatch(&budget, id));
    TEST_ASSERT_EQUAL(IRR_BUDGET_OK,
        irr_budget_settle(&budget, id, measured, uncertainty));
}

static void test_unknown_initial_tank_and_validation(void)
{
    TEST_ASSERT_EQUAL_UINT64(0u, irr_budget_spendable(&budget));
    TEST_ASSERT_EQUAL(IRR_BUDGET_UNKNOWN,
        irr_budget_reserve(&budget, 1u, 1u, 100u, 100u, 0));
    TEST_ASSERT_FALSE(irr_budget_init(NULL, 100u, 0u));
    TEST_ASSERT_FALSE(irr_budget_init(&budget, UINT64_MAX, 0u));
    TEST_ASSERT_FALSE(irr_budget_init(&budget, 100u, 101u));
    TEST_ASSERT_EQUAL(IRR_BUDGET_ARGUMENT,
        irr_budget_reconcile_tank(&budget, 10001u));
    fill();
    TEST_ASSERT_EQUAL(IRR_BUDGET_ARGUMENT,
        irr_budget_reserve(&budget, 1u, 1u, 1u, 0u, 0));
    TEST_ASSERT_EQUAL(IRR_BUDGET_ARGUMENT,
        irr_budget_reserve(&budget, 1u, 1u, UINT64_MAX, 8000u, 0));
    TEST_ASSERT_EQUAL(IRR_BUDGET_ARGUMENT,
        irr_budget_reserve(&budget, 1u, 1u, 1u, 10u, IRR_BUDGET_DAY_US + 1));
}

static void test_live_reservations_share_tank_and_caps(void)
{
    fill();
    reserve(1u, 1u, 5000u);
    TEST_ASSERT_EQUAL_UINT64(4000u, irr_budget_spendable(&budget));
    TEST_ASSERT_EQUAL(IRR_BUDGET_CAP,
        irr_budget_reserve(&budget, 2u, 1u, 4000u, 8000u, 0));
    reserve(2u, 2u, 4000u);
    TEST_ASSERT_EQUAL_UINT64(0u, irr_budget_spendable(&budget));
    TEST_ASSERT_EQUAL(IRR_BUDGET_WATER,
        irr_budget_reserve(&budget, 3u, 3u, 1u, 8000u, 0));
    TEST_ASSERT_EQUAL(IRR_BUDGET_STATE,
        irr_budget_reconcile_tank(&budget, 10000u));
}

static void test_only_never_dispatched_can_be_refunded(void)
{
    fill();
    reserve(1u, 1u, 5000u);
    TEST_ASSERT_EQUAL(IRR_BUDGET_STATE, irr_budget_settle(&budget, 1u, 0u, 0u));
    TEST_ASSERT_EQUAL(IRR_BUDGET_OK, irr_budget_cancel(&budget, 1u));
    TEST_ASSERT_EQUAL_UINT64(9000u, irr_budget_spendable(&budget));
    TEST_ASSERT_EQUAL(IRR_BUDGET_STATE,
        irr_budget_reserve(&budget, 1u, 1u, 5000u, 8000u, 0));
    reserve(2u, 1u, 5000u);
    TEST_ASSERT_EQUAL(IRR_BUDGET_OK, irr_budget_dispatch(&budget, 2u));
    TEST_ASSERT_EQUAL(IRR_BUDGET_OK, irr_budget_dispatch(&budget, 2u));
    TEST_ASSERT_EQUAL(IRR_BUDGET_STATE, irr_budget_cancel(&budget, 2u));
    TEST_ASSERT_EQUAL_UINT64(4000u, irr_budget_spendable(&budget));
}

static void test_actual_excess_and_bounded_uncertainty_are_charged_once(void)
{
    fill();
    reserve(1u, 1u, 1000u);
    settle(1u, 2000u, 500u);
    TEST_ASSERT_EQUAL_UINT64(2500u, budget.lifetime_consumed_ul);
    TEST_ASSERT_EQUAL_UINT64(6500u, irr_budget_spendable(&budget));
    TEST_ASSERT_EQUAL(IRR_BUDGET_STATE, irr_budget_settle(&budget, 1u, 2000u, 500u));
    TEST_ASSERT_EQUAL(IRR_BUDGET_CAP,
        irr_budget_reserve(&budget, 2u, 1u, 6000u, 8000u, 0));
    TEST_ASSERT_EQUAL(IRR_BUDGET_OK, irr_budget_reconcile_tank(&budget, 10000u));
    TEST_ASSERT_EQUAL_UINT64(2500u, budget.lifetime_consumed_ul);
    TEST_ASSERT_EQUAL(IRR_BUDGET_CAP,
        irr_budget_reserve(&budget, 2u, 1u, 6000u, 8000u, 0));
}

static void test_maintenance_depletes_tank_without_plant_attribution(void)
{
    fill();
    reserve(1u, IRR_ZONE_ID_NONE, 5000u);
    settle(1u, 5000u, 0u);
    TEST_ASSERT_EQUAL_UINT64(4000u, irr_budget_spendable(&budget));
    TEST_ASSERT_EQUAL(IRR_BUDGET_OK,
        irr_budget_reserve(&budget, 2u, 1u, 3000u, 3000u, 0));
}

static void test_unknown_cannot_be_cleared_by_time_or_refill(void)
{
    fill();
    reserve(1u, 1u, 1000u);
    settle(1u, 2000u, IRR_OPERATION_VOLUME_UNKNOWN);
    TEST_ASSERT_TRUE(budget.uncertain);
    TEST_ASSERT_FALSE(budget.tank_known);
    TEST_ASSERT_EQUAL_UINT64(2000u, budget.lifetime_consumed_ul);
    TEST_ASSERT_EQUAL(IRR_BUDGET_OK, irr_budget_reconcile_tank(&budget, 10000u));
    TEST_ASSERT_EQUAL(IRR_BUDGET_OK, irr_budget_advance(&budget, IRR_BUDGET_DAY_US));
    TEST_ASSERT_EQUAL(IRR_BUDGET_UNKNOWN,
        irr_budget_reserve(&budget, 2u, 2u, 1u, 8000u, 0));
    TEST_ASSERT_EQUAL_UINT64(0u, irr_budget_spendable(&budget));
}

static void test_unknown_measurement_is_not_zero_or_requested_success(void)
{
    fill();
    reserve(1u, 1u, 1000u);
    settle(1u, IRR_OPERATION_VOLUME_UNKNOWN, 0u);
    TEST_ASSERT_TRUE(budget.uncertain);
    TEST_ASSERT_EQUAL_UINT64(1000u, budget.lifetime_consumed_ul);
    TEST_ASSERT_EQUAL_UINT64(0u, irr_budget_spendable(&budget));
}

static void test_minimum_interval_and_rolling_boundary(void)
{
    fill();
    reserve(1u, 1u, 1000u);
    settle(1u, 1000u, 0u);
    TEST_ASSERT_EQUAL(IRR_BUDGET_INTERVAL,
        irr_budget_reserve(&budget, 2u, 1u, 100u, 8000u, 1000));
    TEST_ASSERT_EQUAL(IRR_BUDGET_OK, irr_budget_advance(&budget, 1000));
    TEST_ASSERT_EQUAL(IRR_BUDGET_OK,
        irr_budget_reserve(&budget, 2u, 1u, 100u, 8000u, 1000));
    settle(2u, 100u, 0u);
    TEST_ASSERT_EQUAL(IRR_BUDGET_OK,
        irr_budget_advance(&budget, IRR_BUDGET_DAY_US - 1));
    TEST_ASSERT_EQUAL(IRR_BUDGET_CAP,
        irr_budget_reserve(&budget, 3u, 1u, 100u, 1100u, 0));
    TEST_ASSERT_EQUAL(IRR_BUDGET_OK,
        irr_budget_advance(&budget, IRR_BUDGET_DAY_US));
    TEST_ASSERT_EQUAL(IRR_BUDGET_OK,
        irr_budget_reserve(&budget, 3u, 1u, 100u, 1100u, 0));
}

static void test_backward_time_rejected_without_mutation(void)
{
    fill();
    reserve(1u, 1u, 100u);
    settle(1u, 100u, 0u);
    TEST_ASSERT_EQUAL(IRR_BUDGET_OK, irr_budget_advance(&budget, 1000));
    irr_budget_t before = budget;
    TEST_ASSERT_EQUAL(IRR_BUDGET_TIME, irr_budget_advance(&budget, 999));
    TEST_ASSERT_EQUAL_MEMORY(&before, &budget, sizeof(budget));
    TEST_ASSERT_EQUAL(IRR_BUDGET_TIME, irr_budget_advance(&budget, IRR_TIME_NEVER));
    TEST_ASSERT_EQUAL(IRR_BUDGET_TIME, irr_budget_advance(&budget, -1));
}

static void test_unknown_reboot_downtime_does_not_refresh_caps(void)
{
    fill();
    reserve(1u, 1u, 1000u);
    settle(1u, 1000u, 0u);
    TEST_ASSERT_EQUAL(IRR_BUDGET_OK, irr_budget_advance(&budget, IRR_BUDGET_DAY_US - 1));
    TEST_ASSERT_EQUAL(IRR_BUDGET_OK, irr_budget_rebase(&budget, 0));
    TEST_ASSERT_EQUAL(IRR_BUDGET_CAP,
        irr_budget_reserve(&budget, 2u, 1u, 1u, 1000u, 0));
    TEST_ASSERT_EQUAL(IRR_BUDGET_OK, irr_budget_advance(&budget, IRR_BUDGET_DAY_US));
    TEST_ASSERT_EQUAL(IRR_BUDGET_OK,
        irr_budget_reserve(&budget, 2u, 1u, 1u, 1000u, 0));
}

static void test_full_ledger_never_evicts_unexpired_debit(void)
{
    fill();
    for (unsigned i = 1; i <= IRR_BUDGET_SLOTS; ++i) {
        reserve(i, i, 1u);
        settle(i, 1u, 0u);
    }
    TEST_ASSERT_EQUAL(IRR_BUDGET_FULL,
        irr_budget_reserve(&budget, 17u, 17u, 1u, 8000u, 0));
    TEST_ASSERT_EQUAL(IRR_BUDGET_OK, irr_budget_advance(&budget, IRR_BUDGET_DAY_US));
    reserve(17u, 17u, 1u);
    TEST_ASSERT_EQUAL(IRR_BUDGET_OK, irr_budget_advance(&budget, INT64_MAX - 1));
    TEST_ASSERT_EQUAL_UINT64(8983u, irr_budget_spendable(&budget));
    TEST_ASSERT_EQUAL(IRR_BUDGET_STATE,
        irr_budget_reserve(&budget, 1u, 1u, 1u, 8000u, 0));
}

static void test_overflow_fences_instead_of_wrapping(void)
{
    fill();
    reserve(1u, 1u, 100u);
    settle(1u, UINT64_MAX - 1u, 10u);
    TEST_ASSERT_TRUE(budget.uncertain);
    TEST_ASSERT_EQUAL_UINT64(0u, irr_budget_spendable(&budget));
    TEST_ASSERT_EQUAL_UINT64(UINT64_MAX, budget.lifetime_consumed_ul);
}

static void test_small_measurement_large_known_uncertainty_saturates(void)
{
    fill();
    reserve(1u, 1u, 100u);
    settle(1u, 1u, UINT64_MAX - 1u);
    TEST_ASSERT_TRUE(budget.uncertain);
    TEST_ASSERT_EQUAL_UINT64(UINT64_MAX, budget.lifetime_consumed_ul);
    for (unsigned i = 0; i < IRR_BUDGET_SLOTS; ++i)
        if (budget.entries[i].id == 1u)
            TEST_ASSERT_EQUAL_UINT64(UINT64_MAX, budget.entries[i].charged_ul);
}

static void test_lifetime_counter_overflow_is_not_a_refund(void)
{
    fill();
    reserve(1u, 1u, 100u);
    settle(1u, UINT64_MAX - 10u, 0u);
    TEST_ASSERT_FALSE(budget.uncertain);
    fill();
    reserve(2u, 2u, 100u);
    settle(2u, 11u, 0u);
    TEST_ASSERT_EQUAL_UINT64(UINT64_MAX, budget.lifetime_consumed_ul);
    TEST_ASSERT_TRUE(budget.uncertain);
}

static void test_live_slots_survive_aging_and_rebase(void)
{
    fill();
    for (unsigned i = 1; i <= IRR_BUDGET_SLOTS; ++i)
        reserve(i, i, 1u);
    TEST_ASSERT_EQUAL(IRR_BUDGET_FULL,
        irr_budget_reserve(&budget, 17u, 17u, 1u, 8000u, 0));
    TEST_ASSERT_EQUAL_UINT64(16u, budget.high_water_id);
    TEST_ASSERT_EQUAL(IRR_BUDGET_OK, irr_budget_advance(&budget, IRR_BUDGET_DAY_US));
    TEST_ASSERT_EQUAL(IRR_BUDGET_OK, irr_budget_rebase(&budget, 0));
    TEST_ASSERT_EQUAL_UINT64(8984u, irr_budget_spendable(&budget));
    TEST_ASSERT_EQUAL(IRR_BUDGET_OK, irr_budget_cancel(&budget, 1u));
    TEST_ASSERT_EQUAL(IRR_BUDGET_STATE, irr_budget_cancel(&budget, 1u));
    reserve(17u, 17u, 1u);
}

static void test_interval_live_zero_settlement_and_cancel(void)
{
    fill();
    reserve(1u, 1u, 100u);
    TEST_ASSERT_EQUAL(IRR_BUDGET_INTERVAL,
        irr_budget_reserve(&budget, 2u, 1u, 100u, 8000u, 1000));
    TEST_ASSERT_EQUAL(IRR_BUDGET_OK, irr_budget_cancel(&budget, 1u));
    TEST_ASSERT_EQUAL(IRR_BUDGET_OK,
        irr_budget_reserve(&budget, 2u, 1u, 100u, 8000u, 1000));
    settle(2u, 0u, 0u);
    TEST_ASSERT_EQUAL(IRR_BUDGET_OK, irr_budget_advance(&budget, 999));
    TEST_ASSERT_EQUAL(IRR_BUDGET_INTERVAL,
        irr_budget_reserve(&budget, 3u, 1u, 100u, 8000u, 1000));
    TEST_ASSERT_EQUAL(IRR_BUDGET_OK, irr_budget_rebase(&budget, 0));
    TEST_ASSERT_EQUAL(IRR_BUDGET_INTERVAL,
        irr_budget_reserve(&budget, 3u, 1u, 100u, 8000u, 1000));
    TEST_ASSERT_EQUAL(IRR_BUDGET_OK, irr_budget_advance(&budget, 1000));
    TEST_ASSERT_EQUAL(IRR_BUDGET_OK,
        irr_budget_reserve(&budget, 3u, 1u, 100u, 8000u, 1000));
}

static void test_excess_over_inventory_keeps_other_reservations(void)
{
    fill();
    reserve(1u, 1u, 100u);
    reserve(2u, 2u, 100u);
    settle(1u, 10001u, 0u);
    TEST_ASSERT_EQUAL_UINT64(0u, budget.available_ul);
    TEST_ASSERT_EQUAL_UINT64(10001u, budget.lifetime_consumed_ul);
    TEST_ASSERT_EQUAL_UINT64(0u, irr_budget_spendable(&budget));
    TEST_ASSERT_EQUAL(IRR_BUDGET_STATE, irr_budget_reconcile_tank(&budget, 10000u));
    TEST_ASSERT_EQUAL(IRR_BUDGET_OK, irr_budget_cancel(&budget, 2u));
}

static void test_staged_reservation_never_mutates_live_ledger_on_refusal(void)
{
    fill();
    irr_budget_t before = budget;
    irr_budget_t candidate = budget;
    TEST_ASSERT_EQUAL(IRR_BUDGET_OK, irr_budget_advance(&candidate, 1000));
    TEST_ASSERT_EQUAL(IRR_BUDGET_WATER,
        irr_budget_reserve(&candidate, 7u, 1u, 9001u, 10000u, 0));
    TEST_ASSERT_EQUAL_MEMORY(&before, &budget, sizeof(budget));
    TEST_ASSERT_EQUAL_UINT64(0u, candidate.high_water_id);
    TEST_ASSERT_EQUAL(IRR_BUDGET_OK,
        irr_budget_reserve(&candidate, 7u, 1u, 100u, 10000u, 0));
    TEST_ASSERT_EQUAL_MEMORY(&before, &budget, sizeof(budget));
    budget = candidate; /* owner publishes only after its durable ADMIT barrier */
    TEST_ASSERT_EQUAL_UINT64(7u, budget.high_water_id);
    TEST_ASSERT_EQUAL_UINT64(8900u, irr_budget_spendable(&budget));
    TEST_ASSERT_EQUAL(IRR_BUDGET_OK, irr_budget_cancel(&budget, 7u));
    TEST_ASSERT_EQUAL_UINT64(7u, budget.high_water_id);
}

static void test_repeated_rebase_preserves_mixed_sixteen_slot_accounting(void)
{
    fill();
    for (unsigned i = 1u; i <= IRR_BUDGET_SLOTS; ++i) reserve(i, i, 1u);
    for (unsigned i = 1u; i <= 8u; ++i) settle(i, 2u, 0u);
    for (unsigned boot = 0; boot < 3u; ++boot) {
        TEST_ASSERT_EQUAL(IRR_BUDGET_OK, irr_budget_rebase(&budget, 0));
        TEST_ASSERT_EQUAL_UINT64(16u, budget.high_water_id);
        TEST_ASSERT_EQUAL_UINT64(16u, budget.lifetime_consumed_ul);
        TEST_ASSERT_EQUAL_UINT64(9984u, budget.available_ul);
        TEST_ASSERT_EQUAL_UINT64(8976u, irr_budget_spendable(&budget));
        TEST_ASSERT_EQUAL(IRR_BUDGET_FULL,
            irr_budget_reserve(&budget, 17u, 17u, 1u, 1000u, 0));
        unsigned terminal = 0u, live = 0u;
        for (unsigned i = 0; i < IRR_BUDGET_SLOTS; ++i) {
            TEST_ASSERT_NOT_EQUAL_UINT64(0u, budget.entries[i].id);
            if (budget.entries[i].terminal) terminal++;
            else live++;
        }
        TEST_ASSERT_EQUAL_UINT32(8u, terminal);
        TEST_ASSERT_EQUAL_UINT32(8u, live);
    }
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_staged_reservation_never_mutates_live_ledger_on_refusal);
    RUN_TEST(test_repeated_rebase_preserves_mixed_sixteen_slot_accounting);
    RUN_TEST(test_unknown_initial_tank_and_validation);
    RUN_TEST(test_live_reservations_share_tank_and_caps);
    RUN_TEST(test_only_never_dispatched_can_be_refunded);
    RUN_TEST(test_actual_excess_and_bounded_uncertainty_are_charged_once);
    RUN_TEST(test_maintenance_depletes_tank_without_plant_attribution);
    RUN_TEST(test_unknown_cannot_be_cleared_by_time_or_refill);
    RUN_TEST(test_unknown_measurement_is_not_zero_or_requested_success);
    RUN_TEST(test_minimum_interval_and_rolling_boundary);
    RUN_TEST(test_backward_time_rejected_without_mutation);
    RUN_TEST(test_unknown_reboot_downtime_does_not_refresh_caps);
    RUN_TEST(test_full_ledger_never_evicts_unexpired_debit);
    RUN_TEST(test_overflow_fences_instead_of_wrapping);
    RUN_TEST(test_small_measurement_large_known_uncertainty_saturates);
    RUN_TEST(test_lifetime_counter_overflow_is_not_a_refund);
    RUN_TEST(test_live_slots_survive_aging_and_rebase);
    RUN_TEST(test_interval_live_zero_settlement_and_cancel);
    RUN_TEST(test_excess_over_inventory_keeps_other_reservations);
    return UNITY_END();
}
