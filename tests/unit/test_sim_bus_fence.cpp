// Include the actual producer to exercise its private post-dispatch boundary;
// no mutable transport test hook is added to the production API.
#include <cstdio>
#include <cstring>
#include <vector>
#define private public
#include "sim/world/rs485_network.h"
#undef private
#include "sim/api/sim_api.cpp"
#include "tests/helpers/shared_owner_fixture.h"
#include "unity.h"

extern "C" void setUp(void) {}
extern "C" void tearDown(void) {}

static void command_exhaustion_revokes_in_the_same_owner_step()
{
    irr_sim_api_init();
    TEST_ASSERT_TRUE(irr_test_owner_attach(0));
    auto &owner = *static_cast<irr::wc::CcuRuntime *>(irr_test_owner_runtime());
    TEST_ASSERT_FALSE(owner.controlSuspended());
    irr_operation_key_t key{}; key.bytes[0] = 99;
    irr_operation_view_t view{}; bool duplicate = false;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, owner.startClientOperation(
        1, owner.effectiveConfigurationRevision(), key, 0, view, duplicate));
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_ID_NONE, owner.commandRequest().operation_id);
    g_network.master_.tx_seq = UINT16_MAX;
    TEST_ASSERT_EQUAL_INT(IRR_MASTER_TX_OK, g_network.transportFault());
    stepWatering(0);
    TEST_ASSERT_EQUAL_INT(IRR_MASTER_TX_EXHAUSTED, g_network.transportFault());
    TEST_ASSERT_TRUE(owner.controlSuspended());
    TEST_ASSERT_TRUE(owner.operationStore().run_state.revoked);
    TEST_ASSERT_FALSE(owner.beginControlRun(0));
    irr_wc_topology_t topology{};
    TEST_ASSERT_TRUE(g_network.snapshot(&topology));
    TEST_ASSERT_TRUE(topology.wc_fault_rs485);
    TEST_ASSERT_FALSE(g_network.pcs_[0].out.pump_on);
    stepWatering(1000);
    TEST_ASSERT_TRUE(owner.operationStore().run_state.revoked);
    TEST_ASSERT_TRUE(owner.operationView(view.id, view));
    TEST_ASSERT_NOT_EQUAL(IRR_OP_OUTCOME_SUCCESS, view.outcome);
}

int main()
{
    UNITY_BEGIN(); RUN_TEST(command_exhaustion_revokes_in_the_same_owner_step);
    return UNITY_END();
}
