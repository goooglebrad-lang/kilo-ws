#include "unity.h"

#include "controllers/wc/ccu/check_coordinator.h"

using namespace irr::wc;

extern "C" void setUp(void) {}
extern "C" void tearDown(void) {}

static void test_boot_ready_after_all_pass(void)
{
    BootIntegrityCoordinator b;
    b.addCheck(1, -1, true, 1000);
    b.addCheck(2, 1, true, 1000);
    b.start();
    b.recordResult(1, true, 100);
    b.recordResult(2, true, 200);
    TEST_ASSERT_TRUE(b.finalize(500));
    TEST_ASSERT_TRUE(b.ready());
}

static void test_boot_blocked_by_failure(void)
{
    BootIntegrityCoordinator b;
    b.addCheck(1, -1, true, 1000);
    b.addCheck(2, 1, true, 1000);
    b.start();
    b.recordResult(1, false, 100); /* dependency fails */
    b.recordResult(2, true, 200);
    TEST_ASSERT_FALSE(b.finalize(500));
    TEST_ASSERT_FALSE(b.ready());
    /* Dependent check is degraded, not silently passed. */
    TEST_ASSERT_EQUAL_INT((int)CheckStatus::Degraded, (int)b.check(1).status);
}

static void test_boot_timeout(void)
{
    BootIntegrityCoordinator b;
    b.addCheck(1, -1, true, 1000);
    b.start();
    /* No result recorded; the bounded deadline expires. */
    TEST_ASSERT_FALSE(b.finalize(2000));
    TEST_ASSERT_EQUAL_INT((int)CheckStatus::Fail, (int)b.check(0).status);
}

static void test_nonblocking_optional_does_not_block(void)
{
    BootIntegrityCoordinator b;
    b.addCheck(1, -1, true, 1000);   /* blocking */
    b.addCheck(2, -1, false, 1000);  /* optional telemetry */
    b.start();
    b.recordResult(1, true, 100);
    b.recordResult(2, false, 200); /* optional fails */
    TEST_ASSERT_TRUE(b.finalize(500)); /* optional does not block readiness */
}

static void test_checkrun_busy(void)
{
    CheckRunCoordinator c;
    uint32_t plan[2] = {1, 2};
    TEST_ASSERT_TRUE(c.start(plan, 2));
    TEST_ASSERT_FALSE(c.start(plan, 2)); /* BUSY while running */
}

static void test_checkrun_cancel_and_incomplete(void)
{
    CheckRunCoordinator c;
    uint32_t plan[2] = {1, 2};
    TEST_ASSERT_TRUE(c.start(plan, 2));
    TEST_ASSERT_TRUE(c.cancel());
    TEST_ASSERT_EQUAL_INT((int)RunStatus::Cancelled, (int)c.status());

    /* Reboot mid-run marks the run incomplete, never PASS. */
    CheckRunCoordinator c2;
    uint32_t p2[2] = {1, 2};
    c2.start(p2, 2);
    c2.markIncomplete();
    TEST_ASSERT_EQUAL_INT((int)RunStatus::Incomplete, (int)c2.status());
}

static void test_checkrun_skipped_unsupported_listed(void)
{
    CheckRunCoordinator c;
    uint32_t plan[3] = {1, 2, 3};
    TEST_ASSERT_TRUE(c.start(plan, 3));

    TEST_ASSERT_TRUE(c.record(1, true, false, true));   /* pass */
    TEST_ASSERT_TRUE(c.record(2, false, true, true));   /* skipped */
    TEST_ASSERT_TRUE(c.record(3, false, false, false)); /* unsupported */

    /* All planned checks are listed, including skipped/unsupported. */
    TEST_ASSERT_EQUAL_INT(3, (int)c.plannedCount());
    TEST_ASSERT_EQUAL_INT(3, (int)c.resultCount());
    TEST_ASSERT_TRUE(c.result(1).skipped);            /* check 2 skipped */
    TEST_ASSERT_FALSE(c.result(2).supported); /* unsupported -> never PASS */
    TEST_ASSERT_FALSE(c.result(2).pass);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_boot_ready_after_all_pass);
    RUN_TEST(test_boot_blocked_by_failure);
    RUN_TEST(test_boot_timeout);
    RUN_TEST(test_nonblocking_optional_does_not_block);
    RUN_TEST(test_checkrun_busy);
    RUN_TEST(test_checkrun_cancel_and_incomplete);
    RUN_TEST(test_checkrun_skipped_unsupported_listed);
    return UNITY_END();
}
