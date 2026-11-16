#ifndef IRR_TEST_SHARED_OWNER_FIXTURE_H
#define IRR_TEST_SHARED_OWNER_FIXTURE_H
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Explicit synthetic commissioning for the default physical fixture only.
 * One use per process: 0 idle schedule, 1 due daily, 2 moisture, 3 monthly,
 * 4 all five destinations due for 5 ml each. */
bool irr_test_owner_attach(unsigned policy);
void *irr_test_owner_runtime(void);
bool irr_test_owner_edit_schedule(void);
uint64_t irr_test_owner_requested_volume(void);
bool irr_test_owner_has_quiescence(uint32_t pc_serial);
#ifdef __cplusplus
}

#include "shared/data/operation_store.h"
/* Explicit synthetic asset for tests, NOT production commissioning defaults.
 * Zones 1..8 are configured plants; 42/73/99 are legacy recovery test assets. */
inline irr_operation_budget_profile_t irr_test_budget_profile()
{
    irr_operation_budget_profile_t profile{};
    profile.id = UINT64_C(0x5445535442554431);
    profile.capacity_ul = UINT64_C(1000000000000);
    profile.reserve_ul = UINT64_C(1000000);
    profile.count = 11;
    for (uint8_t i = 0; i < 8; ++i) profile.zones[i].zone_id = i + 1;
    profile.zones[8].zone_id = 42;
    profile.zones[9].zone_id = 73;
    profile.zones[10].zone_id = 99;
    for (uint8_t i = 0; i < profile.count; ++i) {
        profile.zones[i].rolling_cap_ul = UINT64_C(1000000000000);
        profile.zones[i].minimum_interval_us = 0;
    }
    return profile;
}
constexpr uint64_t IRR_TEST_BUDGET_INVENTORY_UL = UINT64_C(1000000000000);
#endif
#endif
