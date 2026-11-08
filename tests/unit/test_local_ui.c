// Requirements: UI-F-002, WC-T-013
#include "unity.h"

#include "shared/control/local_ui.h"

void setUp(void) {}
void tearDown(void) {}

static void test_ack_does_not_clear_condition(void)
{
    irr_local_ui_t u;
    irr_local_ui_init(&u);

    irr_local_ui_report_fault(&u, true);
    irr_local_ui_acknowledge(&u);
    /* Acknowledged, but the physical condition persists -> still inhibited. */
    TEST_ASSERT_TRUE(u.fault_acknowledged);
    TEST_ASSERT_TRUE(irr_local_ui_inhibited(&u)); /* SC69 */
    TEST_ASSERT_EQUAL_INT(IRR_LED_FAULT, irr_local_ui_led(&u));
}

static void test_clear_after_condition_gone(void)
{
    irr_local_ui_t u;
    irr_local_ui_init(&u);

    irr_local_ui_report_fault(&u, true);
    irr_local_ui_acknowledge(&u);
    irr_local_ui_report_fault(&u, false); /* condition actually clears */
    TEST_ASSERT_FALSE(irr_local_ui_inhibited(&u));
    TEST_ASSERT_FALSE(u.fault_acknowledged); /* ack reset with the condition */
}

static void test_led_priority(void)
{
    irr_local_ui_t u;
    irr_local_ui_init(&u);
    TEST_ASSERT_EQUAL_INT(IRR_LED_OFF, irr_local_ui_led(&u));

    u.ready = true;
    TEST_ASSERT_EQUAL_INT(IRR_LED_READY, irr_local_ui_led(&u));

    u.running = true;
    TEST_ASSERT_EQUAL_INT(IRR_LED_RUNNING, irr_local_ui_led(&u));

    u.provisioning = true;
    TEST_ASSERT_EQUAL_INT(IRR_LED_PROVISIONING, irr_local_ui_led(&u));

    u.fault_condition = true;
    TEST_ASSERT_EQUAL_INT(IRR_LED_FAULT, irr_local_ui_led(&u)); /* highest */
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_ack_does_not_clear_condition);
    RUN_TEST(test_clear_after_condition_gone);
    RUN_TEST(test_led_priority);
    return UNITY_END();
}
