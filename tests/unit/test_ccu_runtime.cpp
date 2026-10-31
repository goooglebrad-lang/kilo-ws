#include "unity.h"

#include "controllers/wc/ccu/ccu_runtime.h"

using namespace irr::wc;

void setUp(void) {}
void tearDown(void) {}

static void test_boot_ready(void)
{
    CcuRuntime rt;
    TEST_ASSERT_FALSE(rt.bootReady(0));

    rt.recordBootCheck(1, true, 0);
    rt.recordBootCheck(2, true, 0);
    TEST_ASSERT_FALSE(rt.bootReady(0)); /* bus check still pending */

    rt.recordBootCheck(3, true, 0);
    TEST_ASSERT_TRUE(rt.bootReady(0));
}

static void test_watering_step_opens_vc(void)
{
    CcuRuntime rt;
    const uint32_t vc = 0x00000001u;
    const uint32_t pc = 0x00000002u;

    rt.recordBootCheck(1, true, 0);
    rt.recordBootCheck(2, true, 0);
    rt.recordBootCheck(3, true, 0);

    TEST_ASSERT_TRUE(rt.commissioning().addDevice(vc, DeviceRole::Vc, 1));
    TEST_ASSERT_TRUE(rt.commissioning().addDevice(pc, DeviceRole::Pc, 2));
    TEST_ASSERT_TRUE(rt.commissioning().bindDestination(vc, 1));
    TEST_ASSERT_TRUE(rt.commissioning().arm(vc));
    TEST_ASSERT_TRUE(rt.commissioning().arm(pc));
    rt.supervisor().noteLink(vc, true, 0);
    rt.supervisor().noteLink(pc, true, 0);

    TEST_ASSERT_TRUE(rt.loop().manualDeliver(1, vc, pc, 0, 5000, 60000000, 30000000));

    WateringCoordinator::Feedback fb;
    WcCommand cmd = rt.step(1000000, 1, fb, nullptr, 0);
    TEST_ASSERT_EQUAL((int)WcCmdKind::VcOpen, (int)cmd.kind);
    TEST_ASSERT_EQUAL_UINT32(vc, cmd.serial);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_boot_ready);
    RUN_TEST(test_watering_step_opens_vc);
    return UNITY_END();
}
