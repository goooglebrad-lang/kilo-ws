// Requirements: SYS-T-003
#include "unity.h"

#include <string.h>

#include "shared/control/operation.h"
#include "shared/control/zone.h"

void setUp(void) {}
void tearDown(void) {}

static void test_zone_identity_valid(void)
{
    irr_zone_identity_t z;
    z.zone_id = 7ull;
    z.scope = IRR_SCOPE_ZONE;
    z.pc_serial = 100u;
    z.vc_serial = 200u;
    z.physical_outlet = 3u;
    z.network_type = IRR_NETWORK_TRUNK;
    TEST_ASSERT_TRUE(irr_zone_identity_valid(&z));

    z.zone_id = IRR_ZONE_ID_NONE;
    TEST_ASSERT_FALSE(irr_zone_identity_valid(&z));

    z.zone_id = 7ull;
    z.physical_outlet = 4u; /* out of range */
    TEST_ASSERT_FALSE(irr_zone_identity_valid(&z));

    z.physical_outlet = 0u;
    z.scope = IRR_SCOPE_ZONE;
    z.pc_serial = 0u; /* zone must bind a PC */
    TEST_ASSERT_FALSE(irr_zone_identity_valid(&z));

    z.pc_serial = 100u;
    z.network_type = IRR_NETWORK_TRUNK;
    z.vc_serial = 0u; /* trunk must bind a VC */
    TEST_ASSERT_FALSE(irr_zone_identity_valid(&z));
}

static void test_operation_request_valid(void)
{
    irr_operation_request_t r = {0};
    r.trigger = IRR_OP_TRIGGER_SCHEDULED;
    r.zone_id = 1ull;
    r.expected_config_revision = 3u;
    r.requested_volume_ul = 5000ull;
    r.window_start_us = 0;
    r.window_close_us = IRR_TIME_NEVER;
    r.expiry_us = 1000000;
    TEST_ASSERT_TRUE(irr_operation_request_valid(&r));

    r.zone_id = IRR_ZONE_ID_NONE;
    TEST_ASSERT_FALSE(irr_operation_request_valid(&r));
    r.zone_id = 1ull;

    r.requested_volume_ul = 0u;
    TEST_ASSERT_FALSE(irr_operation_request_valid(&r));
    r.requested_volume_ul = IRR_OPERATION_VOLUME_UNKNOWN;
    TEST_ASSERT_FALSE(irr_operation_request_valid(&r));
    r.requested_volume_ul = 5000ull;

    r.window_start_us = -1;
    TEST_ASSERT_FALSE(irr_operation_request_valid(&r));
    r.window_start_us = 0;
    r.expiry_us = -1;
    TEST_ASSERT_FALSE(irr_operation_request_valid(&r));
    r.expiry_us = IRR_TIME_NEVER;
    TEST_ASSERT_FALSE(irr_operation_request_valid(&r));
    r.expiry_us = 1000000;
    r.civil_open_epoch_s = 100;
    r.civil_close_epoch_s = 200;
    TEST_ASSERT_TRUE(irr_operation_request_valid(&r));
    r.civil_close_epoch_s = 100;
    TEST_ASSERT_FALSE(irr_operation_request_valid(&r));
    r.civil_close_epoch_s = 0;
    TEST_ASSERT_FALSE(irr_operation_request_valid(&r));
    r.civil_open_epoch_s = -1;
    TEST_ASSERT_FALSE(irr_operation_request_valid(&r));
}

static void test_phase_outcome_separate(void)
{
    /* A terminal phase does not imply success; an uncertain isolation is an
     * outcome, not a phase. */
    TEST_ASSERT_TRUE(irr_operation_phase_valid(IRR_OP_PHASE_TERMINAL));
    TEST_ASSERT_TRUE(irr_operation_outcome_valid(IRR_OP_OUTCOME_UNCERTAIN));
    TEST_ASSERT_FALSE(irr_operation_phase_valid((irr_operation_phase_t)99));
    TEST_ASSERT_FALSE(irr_operation_outcome_valid((irr_operation_outcome_t)99));
    TEST_ASSERT_FALSE(irr_operation_trigger_valid((irr_operation_trigger_t)-1));
    TEST_ASSERT_FALSE(irr_operation_phase_valid((irr_operation_phase_t)-1));
    TEST_ASSERT_FALSE(irr_operation_outcome_valid((irr_operation_outcome_t)-1));
    TEST_ASSERT_FALSE(irr_operation_rejection_valid((irr_operation_rejection_t)-1));
}

static void test_u64_browser_safe(void)
{
    TEST_ASSERT_TRUE(irr_u64_fits_js_safe(9007199254740991ull)); /* 2^53-1 */
    TEST_ASSERT_FALSE(irr_u64_fits_js_safe(9007199254740992ull));

    char buf[24];
    size_t n = irr_u64_decimal(0ull, buf, sizeof(buf));
    TEST_ASSERT_EQUAL_size_t(1, n);
    TEST_ASSERT_EQUAL_CHAR('0', buf[0]);

    n = irr_u64_decimal(9007199254740992ull, buf, sizeof(buf));
    TEST_ASSERT_EQUAL_size_t(16, n);
    TEST_ASSERT_EQUAL_MEMORY("9007199254740992", buf, 16);

    /* Too-small buffer returns 0 and never overflows. */
    TEST_ASSERT_EQUAL_size_t(0, irr_u64_decimal(12345ull, buf, 3));
}

static void test_key_and_canonical_intent(void)
{
    irr_operation_request_t a = {0};
    a.trigger = IRR_OP_TRIGGER_MANUAL;
    a.zone_id = 1u;
    a.requested_volume_ul = 50u;
    a.window_close_us = IRR_TIME_NEVER;
    a.expiry_us = 1000;
    TEST_ASSERT_FALSE(irr_operation_client_key_valid(NULL));
    TEST_ASSERT_FALSE(irr_operation_client_key_valid(&a.client_key));
    a.derived_window = true;
    TEST_ASSERT_FALSE(irr_operation_request_valid(&a));
    a.client_key.bytes[15] = 1u;
    TEST_ASSERT_TRUE(irr_operation_client_key_valid(&a.client_key));
    TEST_ASSERT_TRUE(irr_operation_request_valid(&a));
    irr_operation_request_t b = a;
    b.window_start_us = 20;
    b.window_close_us = 200;
    b.expiry_us = 300;
    TEST_ASSERT_TRUE(irr_operation_request_same_intent(&a, &b));
    a.derived_window = b.derived_window = false;
    TEST_ASSERT_FALSE(irr_operation_request_same_intent(&a, &b));
    b = a;
    b.expiry_us = 300;
    TEST_ASSERT_TRUE(irr_operation_request_same_intent(&a, &b));
    a.trigger = IRR_OP_TRIGGER_SCHEDULED;
    a.derived_window = true;
    TEST_ASSERT_FALSE(irr_operation_request_valid(&a));
    TEST_ASSERT_FALSE(irr_operation_request_same_intent(NULL, &b));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_zone_identity_valid);
    RUN_TEST(test_operation_request_valid);
    RUN_TEST(test_phase_outcome_separate);
    RUN_TEST(test_u64_browser_safe);
    RUN_TEST(test_key_and_canonical_intent);
    return UNITY_END();
}
