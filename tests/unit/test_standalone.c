// Requirements: PC-F-002
#include "unity.h"

#include <string.h>

#include "shared/control/standalone.h"

void setUp(void) {}
void tearDown(void) {}

static irr_standalone_program_t prog(void)
{
    irr_standalone_program_t p;
    memset(&p, 0, sizeof(p));
    p.count = 1;
    p.entry[0].schedule.kind = IRR_RECUR_DAILY;
    p.entry[0].schedule.hour = 6;
    p.entry[0].schedule.minute = 0;
    p.entry[0].schedule.window_minutes = 30;
    p.entry[0].dose_ul = 5000;
    return p;
}

static void test_load_requires_readback_and_enable(void)
{
    irr_standalone_t s;
    irr_standalone_init(&s);

    irr_standalone_program_t p = prog();
    TEST_ASSERT_TRUE(irr_standalone_load(&s, &p));

    /* Loading alone does not enable AUTO authority. */
    TEST_ASSERT_FALSE(s.program.valid);
    TEST_ASSERT_FALSE(s.program.enabled);
    TEST_ASSERT_FALSE(irr_standalone_set_mode(&s, IRR_MODE_AUTO));

    /* Read-back verification makes it valid but still not enabled. */
    TEST_ASSERT_TRUE(irr_standalone_readback(&s, &p));
    TEST_ASSERT_TRUE(s.program.valid);
    TEST_ASSERT_FALSE(irr_standalone_set_mode(&s, IRR_MODE_AUTO)); /* not enabled */

    /* Explicit enable then allows AUTO. */
    TEST_ASSERT_TRUE(irr_standalone_enable(&s));
    TEST_ASSERT_TRUE(irr_standalone_set_mode(&s, IRR_MODE_AUTO));
    TEST_ASSERT_EQUAL_INT(IRR_MODE_AUTO, s.mode);
}

static void test_readback_mismatch_invalidates(void)
{
    irr_standalone_t s;
    irr_standalone_init(&s);

    irr_standalone_program_t p = prog();
    irr_standalone_load(&s, &p);

    irr_standalone_program_t bad = p;
    bad.entry[0].dose_ul = 999999; /* corrupted read-back */
    TEST_ASSERT_FALSE(irr_standalone_readback(&s, &bad));
    TEST_ASSERT_FALSE(s.program.valid);
    TEST_ASSERT_FALSE(irr_standalone_enable(&s));
}

static void test_mode_change_requires_stopped_delivery(void)
{
    irr_standalone_t s;
    irr_standalone_init(&s);

    irr_standalone_program_t p = prog();
    irr_standalone_load(&s, &p);
    irr_standalone_readback(&s, &p);
    irr_standalone_enable(&s);

    irr_standalone_delivery_started(&s);
    /* Ownership change during delivery is rejected (SC56). */
    TEST_ASSERT_FALSE(irr_standalone_set_mode(&s, IRR_MODE_AUTO));
    TEST_ASSERT_FALSE(irr_standalone_set_mode(&s, IRR_MODE_TEST));

    irr_standalone_delivery_stopped(&s);
    TEST_ASSERT_TRUE(irr_standalone_set_mode(&s, IRR_MODE_AUTO));
}

static void test_disable_reverts_authority(void)
{
    irr_standalone_t s;
    irr_standalone_init(&s);

    irr_standalone_program_t p = prog();
    irr_standalone_load(&s, &p);
    irr_standalone_readback(&s, &p);
    irr_standalone_enable(&s);
    TEST_ASSERT_TRUE(irr_standalone_set_mode(&s, IRR_MODE_AUTO));

    irr_standalone_disable(&s);
    TEST_ASSERT_FALSE(s.program.enabled);
    TEST_ASSERT_TRUE(irr_standalone_set_mode(&s, IRR_MODE_SLAVE));
    TEST_ASSERT_FALSE(irr_standalone_set_mode(&s, IRR_MODE_AUTO)); /* re-enable needed */
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_load_requires_readback_and_enable);
    RUN_TEST(test_readback_mismatch_invalidates);
    RUN_TEST(test_mode_change_requires_stopped_delivery);
    RUN_TEST(test_disable_reverts_authority);
    return UNITY_END();
}
