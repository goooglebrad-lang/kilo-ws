// Requirements: WC-T-010
#include "unity.h"

#include <cstring>
#include <new>
#include <type_traits>

#include "controllers/wc/ccu/ccu_runtime.h"
#include "controllers/pc/pc_controller.h"
#include "shared/comm/message.h"
#include "shared/data/media.h"
#include "tests/helpers/shared_owner_fixture.h"

using namespace irr::wc;

void setUp(void) {}
void tearDown(void) {}

#define OP_REGION 8192u
static uint8_t g_op_backing[OP_REGION];
static irr_media_t g_op_media;
static_assert(!std::is_copy_constructible<CcuRuntime>::value, "owner must not copy bound references");
static_assert(!std::is_move_constructible<CcuRuntime>::value, "owner must keep its checked store address");
static_assert(!std::is_copy_constructible<WateringCoordinator>::value, "cannot clone a command owner");
static_assert(!std::is_move_constructible<WateringCoordinator>::value, "queue references must stay stable");
/* Independent synthetic provisioning authority, not read from journal bytes. */
static const irr_operation_store_identity_t g_storage_identity =
    {{0x31, 0x72, 0xB4, 0x19, 0x08, 0xD1, 0x22, 0x63,
      0xA9, 0x55, 0xC0, 0x04, 0x7B, 0x91, 0xE2, 0x16}};

static void configure_synthetic_flow(CcuRuntime &rt)
{
    TEST_ASSERT_TRUE(rt.configureCommonMeter(true));
    /* SYNTHETIC qualification and timing, not production defaults. */
    TEST_ASSERT_TRUE(rt.configureFlowObservation(1, 10000));
}

static void synthetic_quiet_sample(WateringCoordinator::Feedback &fb,
                                   irr_time_us now, uint64_t cumulative_pulses)
{
    fb.common_flow_pulses = cumulative_pulses;
    fb.common_flow_validity = IRR_VALIDITY_VALID;
    fb.common_flow_sampled_us = now;
}

static bool configure_fixture_store(CcuRuntime &rt, irr_media_t *media,
    uint32_t base, uint32_t size, irr_time_us now)
{
    if (!rt.configureStorageIdentity(g_storage_identity) ||
        !rt.configureCommonMeter(true) || /* calibrated synthetic test meter */
        !rt.configureBudgetProfile(irr_test_budget_profile(), true) ||
        !rt.configureOperationStore(media, base, size, now)) return false;
    /* Explicit first-run authorization for a fresh synthetic asset only.
     * Never resume an older journal or adopt its recovered run identifier. */
    if (rt.operationStore().run_guard_id == 0u) {
        irr_budget_t budget{};
        if (!rt.budgetSnapshot(budget)) return false;
        if (!budget.tank_known && rt.reconcileBudgetInventory(IRR_TEST_BUDGET_INVENTORY_UL,
                now, true) != IRR_OPERATION_STORE_OK) return false;
        return rt.beginControlRun(now);
    }
    return true;
}

static void reset_operation_media(void)
{
    memset(g_op_backing, 0xFF, sizeof(g_op_backing));
    irr_media_init(&g_op_media, IRR_MEDIA_FRAM, g_op_backing,
                    sizeof(g_op_backing), 1u);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_provision_empty(&g_op_media, 0u, OP_REGION, &g_storage_identity));
}

static void configure_operation_store(CcuRuntime &rt, irr_time_us now_us = 0)
{
    reset_operation_media();
    TEST_ASSERT_TRUE(
        configure_fixture_store(rt, &g_op_media, 0u, OP_REGION, now_us));
}

static void test_boot_ready(void)
{
    CcuRuntime rt;
    configure_operation_store(rt);
    TEST_ASSERT_FALSE(rt.bootReady(0));

    rt.recordBootCheck(1, true, 0);
    rt.recordBootCheck(2, true, 0);
    TEST_ASSERT_FALSE(rt.bootReady(0)); /* bus check still pending */

    rt.recordBootCheck(3, true, 0);
    TEST_ASSERT_TRUE(rt.bootReady(0));
}

static void test_unconfigured_operation_store_blocks_boot_readiness(void)
{
    /* Identity/config/bus can pass without durable admission storage. Even an
     * explicit "storage pass" result cannot make readiness true: it is derived
     * from the real store, which remains unrecovered. */
    CcuRuntime rt;
    rt.recordBootCheck(IRR_CCU_BOOT_CHECK_IDENTITY, true, 0);
    rt.recordBootCheck(IRR_CCU_BOOT_CHECK_CONFIG, true, 0);
    rt.recordBootCheck(IRR_CCU_BOOT_CHECK_BUS, true, 0);
    rt.recordBootCheck(IRR_CCU_BOOT_CHECK_OPERATION_STORE, true, 0);

    TEST_ASSERT_FALSE(rt.operationStoreReady());
    TEST_ASSERT_FALSE(rt.bootReady(0));
    TEST_ASSERT_EQUAL_INT((int)CheckStatus::Fail,
                          (int)rt.boot().check(3).status);
}

static void test_configured_operation_store_completes_readiness(void)
{
    CcuRuntime rt;
    reset_operation_media();
    rt.recordBootCheck(IRR_CCU_BOOT_CHECK_IDENTITY, true, 0);
    rt.recordBootCheck(IRR_CCU_BOOT_CHECK_CONFIG, true, 0);
    rt.recordBootCheck(IRR_CCU_BOOT_CHECK_BUS, true, 0);
    TEST_ASSERT_FALSE(rt.bootReady(0)); /* store still unconfigured */

    TEST_ASSERT_TRUE(configure_fixture_store(rt, &g_op_media, 0u, OP_REGION, 0));
    TEST_ASSERT_TRUE(rt.operationStoreReady());
    TEST_ASSERT_TRUE(rt.bootReady(0));
    TEST_ASSERT_EQUAL_INT((int)CheckStatus::Pass,
                          (int)rt.boot().check(3).status);
}

static void test_watering_step_opens_vc(void)
{
    CcuRuntime rt;
    configure_operation_store(rt);
    const uint32_t vc = 0x00000001u;
    const uint32_t pc = 0x00000002u;

    rt.recordBootCheck(1, true, 0);
    rt.recordBootCheck(2, true, 0);
    rt.recordBootCheck(3, true, 0);

    TEST_ASSERT_TRUE(rt.commissioning().addDevice(vc, DeviceRole::Vc, 1));
    TEST_ASSERT_TRUE(rt.commissioning().addDevice(pc, DeviceRole::Pc, 2));
    TEST_ASSERT_TRUE(rt.commissioning().bindDestination(vc, 1));
    TEST_ASSERT_TRUE(rt.commissioning().bindZone(42u, 1, pc, vc, 0));
    TEST_ASSERT_TRUE(rt.commissioning().arm(vc));
    TEST_ASSERT_TRUE(rt.commissioning().arm(pc));
    rt.supervisor().noteLink(vc, true, 0);
    rt.supervisor().noteLink(pc, true, 0);

    TEST_ASSERT_TRUE(rt.loop().manualDeliver(1, vc, pc, 0, 5000, 60000000, 30000000, 0));

    WateringCoordinator::Feedback fb;
    WcCommand cmd = rt.step(1000000, fb, nullptr, nullptr);
    TEST_ASSERT_EQUAL((int)WcCmdKind::VcOpen, (int)cmd.kind);
    TEST_ASSERT_EQUAL_UINT32(vc, cmd.serial);
}

static void test_late_boot_results_accepted(void)
{
    /* F09: results that arrive after startup/discovery (nonzero time) must be
     * accepted, not rejected against an implicit zero deadline. */
    CcuRuntime rt;
    configure_operation_store(rt);
    rt.recordBootCheck(1, true, 1000000);
    rt.recordBootCheck(2, true, 1000000);
    rt.recordBootCheck(3, true, 1000000);
    TEST_ASSERT_TRUE(rt.bootReady(2000000));
}

static void test_step_gated_on_boot_readiness(void)
{
    /* F09: automatic admission must be gated on boot readiness. */
    CcuRuntime rt;
    configure_operation_store(rt);
    const uint32_t vc = 0x00000001u;
    const uint32_t pc = 0x00000002u;

    TEST_ASSERT_TRUE(rt.commissioning().addDevice(vc, DeviceRole::Vc, 1));
    TEST_ASSERT_TRUE(rt.commissioning().addDevice(pc, DeviceRole::Pc, 2));
    TEST_ASSERT_TRUE(rt.commissioning().bindDestination(vc, 1));
    TEST_ASSERT_TRUE(rt.commissioning().bindZone(42u, 1, pc, vc, 0));
    TEST_ASSERT_TRUE(rt.commissioning().arm(vc));
    TEST_ASSERT_TRUE(rt.commissioning().arm(pc));
    rt.supervisor().noteLink(vc, true, 0);
    rt.supervisor().noteLink(pc, true, 0);
    TEST_ASSERT_TRUE(rt.loop().manualDeliver(1, vc, pc, 0, 5000, 60000000, 30000000, 0));

    /* Identity check only: config and bus checks still pending. */
    rt.recordBootCheck(1, true, 0);
    WateringCoordinator::Feedback fb;
    WcCommand cmd = rt.step(1000000, fb, nullptr, nullptr);
    TEST_ASSERT_EQUAL((int)WcCmdKind::None, (int)cmd.kind); /* no admission */

    /* Readiness loss cancelled the old queued admission; readiness must not
     * silently revive it. A new explicit request can proceed. */
    rt.recordBootCheck(2, true, 0);
    rt.recordBootCheck(3, true, 0);
    cmd = rt.step(1000000, fb, nullptr, nullptr);
    TEST_ASSERT_EQUAL((int)WcCmdKind::None, (int)cmd.kind);
    irr_operation_store_entry_t cancelled;
    TEST_ASSERT_TRUE(irr_operation_store_get(&rt.operationStore(), 1u, &cancelled));
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_CANCELLED, cancelled.view.outcome);
    TEST_ASSERT_TRUE(rt.loop().manualDeliver(1, vc, pc, 0, 5000,
                                            60000000, 30000000, 1000000));
    cmd = rt.step(1000000, fb, nullptr, nullptr);
    TEST_ASSERT_EQUAL((int)WcCmdKind::VcOpen, (int)cmd.kind);
}

static void test_discovery_does_not_establish_arming(void)
{
    CcuRuntime rt;
    TEST_ASSERT_TRUE(rt.commissioning().addDevice(1, DeviceRole::Vc, 1));
    TEST_ASSERT_TRUE(rt.commissioning().bindDestination(1, 0));
    TEST_ASSERT_FALSE(rt.commissioning().bindZone(42u, 0, 2, 1, 0)); /* missing PC */
    rt.supervisor().noteLink(1, true, 0);
    const DeviceRecord *device = rt.commissioning().find(1);
    TEST_ASSERT_TRUE(device->link_up);
    TEST_ASSERT_FALSE(device->armed);
    TEST_ASSERT_TRUE(rt.commissioning().arm(1));
    TEST_ASSERT_TRUE(device->armed);
}

static void test_status_source_and_phase_are_bound_to_active_delivery(void)
{
    CcuRuntime rt;
    configure_operation_store(rt);
    for (uint32_t check = 1; check <= 3; check++) {
        rt.recordBootCheck(check, true, 0);
    }
    TEST_ASSERT_FALSE(rt.acceptsStatusFrom(1, IRR_MSG_STATUS_ACK));
    TEST_ASSERT_TRUE(rt.commissioning().addDevice(1, DeviceRole::Vc, 1));
    TEST_ASSERT_TRUE(rt.commissioning().addDevice(2, DeviceRole::Pc, 2));
    TEST_ASSERT_TRUE(rt.commissioning().addDevice(3, DeviceRole::Vc, 3));
    TEST_ASSERT_TRUE(rt.commissioning().bindDestination(1, 0));
    TEST_ASSERT_TRUE(rt.commissioning().bindZone(42u, 0, 2, 1, 0));
    TEST_ASSERT_TRUE(rt.commissioning().arm(1));
    TEST_ASSERT_TRUE(rt.commissioning().arm(2));
    rt.supervisor().noteLink(1, true, 0);
    rt.supervisor().noteLink(2, true, 0);
    TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 5000, 60000000, 30000000, 0));
    WateringCoordinator::Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen,
                         (int)rt.step(0, fb, nullptr, nullptr).kind);
    const irr_operation_id_t op = rt.watering().current().operation_id;
    TEST_ASSERT_TRUE(irr_operation_id_valid(op));

    /* A status from a different VC must not start the pump. */
    TEST_ASSERT_FALSE(rt.acceptsStatusFrom(3, IRR_MSG_STATUS_ACK));
    TEST_ASSERT_FALSE(rt.acceptsStatusFrom(2, IRR_MSG_STATUS_ACK));
    TEST_ASSERT_FALSE(rt.acceptsStatusFrom(0, IRR_MSG_STATUS_ACK));
    TEST_ASSERT_FALSE(rt.acceptsStatusFrom(255, IRR_MSG_STATUS_ACK));
    TEST_ASSERT_FALSE(rt.acceptsStatusFrom(2, IRR_MSG_PC_STATUS_ACK, op));
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None,
                         (int)rt.step(1000, fb, nullptr, nullptr).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::AwaitVcAck, (int)rt.watering().phase());

    TEST_ASSERT_TRUE(rt.acceptsStatusFrom(1, IRR_MSG_STATUS_ACK));
    fb.vc_open_ack = true;
    rt.step(2000, fb, nullptr, nullptr);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart,
                         (int)rt.step(3000, fb, nullptr, nullptr).kind);

    /* PC status is accepted only when it names the active operation. */
    TEST_ASSERT_FALSE(rt.acceptsStatusFrom(2, IRR_MSG_PC_STATUS_ACK,
                                           IRR_OPERATION_ID_NONE));
    TEST_ASSERT_FALSE(rt.acceptsStatusFrom(2, IRR_MSG_PC_STATUS_ACK, op - 1u));
    TEST_ASSERT_FALSE(rt.acceptsStatusFrom(2, IRR_MSG_PC_STATUS_ACK, op + 1u));
    TEST_ASSERT_TRUE(rt.acceptsStatusFrom(2, IRR_MSG_PC_STATUS_ACK, op));
    TEST_ASSERT_FALSE(rt.acceptsStatusFrom(1, IRR_MSG_PC_STATUS_ACK, op));
    TEST_ASSERT_FALSE(rt.acceptsStatusFrom(2, IRR_MSG_HELLO_ACK, op));

    /* Matched PC status remains observable while the VC is being isolated. */
    fb = WateringCoordinator::Feedback{};
    fb.pc_dose_complete = true;
    fb.pc_dose_ul = 5000;
    fb.pc_dose_validity = IRR_VALIDITY_VALID;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop,
                         (int)rt.step(4000, fb, nullptr, nullptr).kind);
    fb = WateringCoordinator::Feedback{};
    fb.pc_terminal = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose,
                         (int)rt.step(5000, fb, nullptr, nullptr).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Isolating,
                         (int)rt.watering().phase());
    TEST_ASSERT_TRUE(rt.acceptsStatusFrom(2, IRR_MSG_PC_STATUS_ACK, op));
    TEST_ASSERT_FALSE(rt.acceptsStatusFrom(2, IRR_MSG_PC_STATUS_ACK, op + 1u));
}

static void test_discovery_bridge_rejects_invalid_identity(void)
{
    TEST_ASSERT_EQUAL_INT(0, irr_ccu_runtime_add_device(0, 0, 1));
    TEST_ASSERT_EQUAL_INT(0, irr_ccu_runtime_add_device(9000, 2, 1));
    TEST_ASSERT_EQUAL_INT(0, irr_ccu_runtime_add_device(9000, 0, 0));
    TEST_ASSERT_EQUAL_INT(0, irr_ccu_runtime_add_device(9000, 0, 255));
    TEST_ASSERT_EQUAL_INT(0, irr_ccu_runtime_add_device(9000, 0, 34));
}

static void test_readiness_failure_preserves_stop_and_isolation(void)
{
    CcuRuntime rt;
    configure_operation_store(rt);
    for (uint32_t check = 1; check <= 3; check++) {
        rt.recordBootCheck(check, true, 0);
    }
    TEST_ASSERT_TRUE(rt.commissioning().addDevice(1, DeviceRole::Vc, 1));
    TEST_ASSERT_TRUE(rt.commissioning().addDevice(2, DeviceRole::Pc, 2));
    TEST_ASSERT_TRUE(rt.commissioning().bindDestination(1, 0));
    TEST_ASSERT_TRUE(rt.commissioning().bindZone(42u, 0, 2, 1, 0));
    TEST_ASSERT_TRUE(rt.commissioning().arm(1));
    TEST_ASSERT_TRUE(rt.commissioning().arm(2));
    rt.supervisor().noteLink(1, true, 0);
    rt.supervisor().noteLink(2, true, 0);
    TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 5000, 60000000, 30000000, 0));
    WateringCoordinator::Feedback fb;
    rt.step(0, fb, nullptr, nullptr);
    fb.vc_open_ack = true;
    rt.step(1000, fb, nullptr, nullptr);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart,
                         (int)rt.step(2000, fb, nullptr, nullptr).kind);

    rt.recordBootCheck(2, false, 3000);
    TEST_ASSERT_FALSE(rt.bootReady(3000));
    WcCommand stop_cmd = rt.step(3000, fb, nullptr, nullptr);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop, (int)stop_cmd.kind);
    TEST_ASSERT_EQUAL_UINT64(rt.watering().current().operation_id,
                             stop_cmd.operation_id);
    fb.pc_terminal = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose,
                         (int)rt.step(4000, fb, nullptr, nullptr).kind);
    fb.vc_closed_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None,
                         (int)rt.step(5000, fb, nullptr, nullptr).kind);
    TEST_ASSERT_FALSE(rt.watering().active());
}

static void commission_runtime(CcuRuntime &rt)
{
    for (uint32_t check = 1; check <= 3; check++) {
        rt.recordBootCheck(check, true, 0);
    }
    TEST_ASSERT_TRUE(rt.commissioning().addDevice(1, DeviceRole::Vc, 1));
    TEST_ASSERT_TRUE(rt.commissioning().addDevice(2, DeviceRole::Pc, 2));
    TEST_ASSERT_TRUE(rt.commissioning().bindDestination(1, 0));
    TEST_ASSERT_TRUE(rt.commissioning().bindZone(42u, 0, 2, 1, 0));
    TEST_ASSERT_TRUE(rt.commissioning().arm(1));
    TEST_ASSERT_TRUE(rt.commissioning().arm(2));
    rt.supervisor().noteLink(1, true, 0);
    rt.supervisor().noteLink(2, true, 0);
}

static irr_operation_id_t start_delivery(CcuRuntime &rt)
{
    TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 5000,
                                             60000000, 30000000, 0));
    WateringCoordinator::Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen,
                          (int)rt.step(0, fb, nullptr, nullptr).kind);
    fb.vc_open_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None,
                          (int)rt.step(1000, fb, nullptr, nullptr).kind);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart,
                          (int)rt.step(2000, fb, nullptr, nullptr).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Delivering,
                          (int)rt.watering().phase());
    return rt.watering().current().operation_id;
}

static void complete_abort(CcuRuntime &rt, irr_time_us start_us)
{
    WateringCoordinator::Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop,
                          (int)rt.step(start_us, fb, nullptr, nullptr).kind);
    fb.pc_terminal = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose,
                          (int)rt.step(start_us + 1000, fb, nullptr, nullptr).kind);
    fb.vc_closed_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None,
                          (int)rt.step(start_us + 2000, fb, nullptr, nullptr).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Idle,
                          (int)rt.watering().phase());
}

static void test_runtime_stop_active_reports_acceptance_not_terminal(void)
{
    CcuRuntime rt;
    configure_operation_store(rt);
    commission_runtime(rt);
    const irr_operation_id_t op = start_delivery(rt);
    TEST_ASSERT_TRUE(irr_operation_id_valid(op));

    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&rt.operationStore(), op, &entry));
    TEST_ASSERT_FALSE(entry.terminal_committed);

    TEST_ASSERT_EQUAL_INT(
        (int)CcuRuntime::StopOperationResult::ActiveStopAccepted,
        (int)rt.stopOperation(op, 3000));
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Aborting,
                          (int)rt.watering().phase());
    /* Acceptance is not a durable terminal. */
    TEST_ASSERT_TRUE(irr_operation_store_get(&rt.operationStore(), op, &entry));
    TEST_ASSERT_FALSE(entry.terminal_committed);

    complete_abort(rt, 3000);
    TEST_ASSERT_TRUE(irr_operation_store_get(&rt.operationStore(), op, &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_UNCERTAIN, entry.view.outcome);
}

static void test_runtime_stop_queued_reports_durable_cancellation(void)
{
    CcuRuntime rt;
    configure_operation_store(rt);
    commission_runtime(rt);
    const irr_operation_id_t active = start_delivery(rt);
    TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 7000,
                                             60000000, 30000000, 2000));
    const irr_operation_id_t queued = active + 1u;

    TEST_ASSERT_EQUAL_INT(
        (int)CcuRuntime::StopOperationResult::QueuedCancelled,
        (int)rt.stopOperation(queued, 3000));
    TEST_ASSERT_EQUAL_UINT64(active, rt.watering().current().operation_id);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Delivering,
                          (int)rt.watering().phase());

    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&rt.operationStore(), queued,
                                             &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_CANCELLED, entry.view.outcome);
    TEST_ASSERT_TRUE(irr_operation_store_get(&rt.operationStore(), active,
                                             &entry));
    TEST_ASSERT_FALSE(entry.terminal_committed);
}

static void test_runtime_stop_unknown_id_is_rejected(void)
{
    CcuRuntime rt;
    configure_operation_store(rt);
    commission_runtime(rt);
    const irr_operation_id_t op = start_delivery(rt);

    TEST_ASSERT_EQUAL_INT((int)CcuRuntime::StopOperationResult::Rejected,
                          (int)rt.stopOperation(IRR_OPERATION_ID_NONE, 3000));
    TEST_ASSERT_EQUAL_INT((int)CcuRuntime::StopOperationResult::Rejected,
                          (int)rt.stopOperation(op + 100u, 3000));
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Delivering,
                          (int)rt.watering().phase());
    TEST_ASSERT_EQUAL_UINT64(op, rt.watering().current().operation_id);
}

static void test_runtime_queued_stop_storage_failure_fences_admission(void)
{
    CcuRuntime rt;
    configure_operation_store(rt);
    commission_runtime(rt);
    const irr_operation_id_t active = start_delivery(rt);
    TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 7000,
                                             60000000, 30000000, 2000));
    const irr_operation_id_t queued = active + 1u;

    g_op_media.fault.fail_sync = true;
    /* No durable CANCELLED record: reject and fence rather than silently
     * dropping the queued operation. */
    TEST_ASSERT_EQUAL_INT((int)CcuRuntime::StopOperationResult::Rejected,
                          (int)rt.stopOperation(queued, 3000));
    TEST_ASSERT_FALSE(rt.operationStore().ready);
    TEST_ASSERT_FALSE(rt.loop().manualDeliver(0, 1, 2, 0, 9000,
                                              60000000, 30000000, 3000));
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Delivering,
                          (int)rt.watering().phase());
}

static void test_runtime_abort_all_cancels_queue_then_stops_active(void)
{
    CcuRuntime rt;
    configure_operation_store(rt);
    commission_runtime(rt);
    const irr_operation_id_t active = start_delivery(rt);
    TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 7000,
                                             60000000, 30000000, 2000));
    const irr_operation_id_t queued = active + 1u;

    rt.abortAll(3000);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Aborting,
                          (int)rt.watering().phase());

    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&rt.operationStore(), queued,
                                             &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_CANCELLED, entry.view.outcome);

    complete_abort(rt, 3000);
    TEST_ASSERT_TRUE(irr_operation_store_get(&rt.operationStore(), active,
                                             &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_UNCERTAIN, entry.view.outcome);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None,
                          (int)rt.step(6000, WateringCoordinator::Feedback{},
                                       nullptr, nullptr).kind);
}

static void test_runtime_abort_all_storage_failure_still_stops_active(void)
{
    CcuRuntime rt;
    configure_operation_store(rt);
    commission_runtime(rt);
    start_delivery(rt);
    TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 7000,
                                             60000000, 30000000, 2000));

    g_op_media.fault.fail_sync = true;
    rt.abortAll(3000);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Aborting,
                          (int)rt.watering().phase());
    TEST_ASSERT_FALSE(rt.operationStore().ready);

    /* The queued cancellation could not be made durable, but the active hazard
     * still gets its bounded stop/isolation sequence. */
    WateringCoordinator::Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop,
                          (int)rt.step(3000, fb, nullptr, nullptr).kind);
    fb.pc_terminal = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose,
                          (int)rt.step(4000, fb, nullptr, nullptr).kind);
    fb.vc_closed_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None,
                          (int)rt.step(5000, fb, nullptr, nullptr).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Idle,
                          (int)rt.watering().phase());
    TEST_ASSERT_FALSE(rt.operationStore().ready);
}

static void test_aborted_phase_accepts_stop_and_close_acks(void)
{
    /* VC loss mid-delivery enters Aborted and emits PC_STOP. */
    CcuRuntime rt;
    configure_operation_store(rt);
    commission_runtime(rt);
    const irr_operation_id_t op = start_delivery(rt);
    rt.supervisor().noteLink(1, false, 3000);

    WateringCoordinator::Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop,
                          (int)rt.step(3000, fb, nullptr, nullptr).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Aborted,
                          (int)rt.watering().phase());
    TEST_ASSERT_TRUE(rt.acceptsStatusFrom(2, IRR_MSG_PC_STATUS_ACK, op));
    TEST_ASSERT_TRUE(rt.acceptsStatusFrom(1, IRR_MSG_STATUS_ACK));
    TEST_ASSERT_FALSE(rt.acceptsStatusFrom(2, IRR_MSG_PC_STATUS_ACK, op + 1u));
    fb.pc_terminal = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None,
                          (int)rt.step(4000, fb, nullptr, nullptr).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Idle,
                          (int)rt.watering().phase());

    /* PC loss mid-delivery enters Aborted and emits VC_CLOSE. */
    CcuRuntime close_rt;
    configure_operation_store(close_rt);
    commission_runtime(close_rt);
    const irr_operation_id_t close_op = start_delivery(close_rt);
    close_rt.supervisor().noteLink(2, false, 3000);

    WateringCoordinator::Feedback close_fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose,
                          (int)close_rt.step(3000, close_fb, nullptr,
                                             nullptr).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Aborted,
                          (int)close_rt.watering().phase());
    TEST_ASSERT_TRUE(close_rt.acceptsStatusFrom(1, IRR_MSG_STATUS_ACK));
    TEST_ASSERT_TRUE(
        close_rt.acceptsStatusFrom(2, IRR_MSG_PC_STATUS_ACK, close_op));
    TEST_ASSERT_FALSE(
        close_rt.acceptsStatusFrom(2, IRR_MSG_PC_STATUS_ACK, close_op + 1u));
    close_fb.vc_closed_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None,
                          (int)close_rt.step(4000, close_fb, nullptr,
                                             nullptr).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Idle,
                          (int)close_rt.watering().phase());
}

static CcuRuntime &bridge_runtime(void)
{
    return *static_cast<CcuRuntime *>(irr_ccu_runtime_instance());
}

static void configure_bridge_runtime(void)
{
    CcuRuntime &rt = bridge_runtime();
    /* Independent synthetic assets, not a product reset/recovery endpoint. */
    rt.~CcuRuntime();
    new (&rt) CcuRuntime();
    reset_operation_media();
    TEST_ASSERT_TRUE(irr_ccu_runtime_configure_storage_identity(g_storage_identity.bytes,
                                                                sizeof(g_storage_identity.bytes)));
    TEST_ASSERT_TRUE(rt.configureBudgetProfile(irr_test_budget_profile(), true));
    TEST_ASSERT_TRUE(rt.configureCommonMeter(true));
    TEST_ASSERT_TRUE(irr_ccu_runtime_configure_operation_store(
        &g_op_media, 0u, OP_REGION, 0));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        rt.reconcileBudgetInventory(IRR_TEST_BUDGET_INVENTORY_UL, 0, true));
    TEST_ASSERT_TRUE(irr_ccu_runtime_begin_control_run(0));
    irr_ccu_runtime_record_boot(IRR_CCU_BOOT_CHECK_IDENTITY, true, 0);
    irr_ccu_runtime_record_boot(IRR_CCU_BOOT_CHECK_CONFIG, true, 0);
    irr_ccu_runtime_record_boot(IRR_CCU_BOOT_CHECK_BUS, true, 0);
    if (rt.commissioning().find(1) == nullptr) {
        TEST_ASSERT_EQUAL_INT(1, irr_ccu_runtime_add_device(1, 0, 1));
        TEST_ASSERT_EQUAL_INT(1, irr_ccu_runtime_add_device(2, 1, 2));
        TEST_ASSERT_EQUAL_INT(1, irr_ccu_runtime_bind_destination(1, 0));
    }
    TEST_ASSERT_TRUE(rt.commissioning().bindZone(42u, 0, 2, 1, 0)); /* explicit fixture config */
    TEST_ASSERT_FALSE(rt.recoveryRequired());
    TEST_ASSERT_EQUAL_INT(1, irr_ccu_runtime_arm(1));
    TEST_ASSERT_EQUAL_INT(1, irr_ccu_runtime_arm(2));
    rt.supervisor().noteLink(1, true, 0);
    rt.supervisor().noteLink(2, true, 0);
}

static void test_c_bridge_stop_operation_returns_typed_outcome(void)
{
    configure_bridge_runtime();
    CcuRuntime &rt = bridge_runtime();
    const irr_operation_id_t active = start_delivery(rt);
    TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 7000,
                                             60000000, 30000000, 2000));
    const irr_operation_id_t queued = active + 1u;

    TEST_ASSERT_EQUAL_INT(IRR_CCU_STOP_QUEUED_CANCELLED,
                          irr_ccu_runtime_stop_operation(queued, 3000));
    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&rt.operationStore(), queued,
                                             &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);

    TEST_ASSERT_EQUAL_INT(IRR_CCU_STOP_ACTIVE_ACCEPTED,
                          irr_ccu_runtime_stop_operation(active, 3000));
    TEST_ASSERT_TRUE(irr_operation_store_get(&rt.operationStore(), active,
                                             &entry));
    TEST_ASSERT_FALSE(entry.terminal_committed);

    TEST_ASSERT_EQUAL_INT(IRR_CCU_STOP_REJECTED,
                          irr_ccu_runtime_stop_operation(IRR_OPERATION_ID_NONE,
                                                         3000));
    complete_abort(rt, 3000);
}

static void test_c_bridge_abort_all_requests_stop_and_cancels_queue(void)
{
    configure_bridge_runtime();
    CcuRuntime &rt = bridge_runtime();
    const irr_operation_id_t active = start_delivery(rt);
    TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 7000,
                                             60000000, 30000000, 2000));
    const irr_operation_id_t queued = active + 1u;

    irr_ccu_runtime_abort_all(3000);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Aborting,
                          (int)rt.watering().phase());
    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&rt.operationStore(), queued,
                                             &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_CANCELLED, entry.view.outcome);
    complete_abort(rt, 3000);
}

static void test_c_bridge_invalid_time_stop_rejects_but_abort_proceeds(void)
{
    configure_bridge_runtime();
    CcuRuntime &rt = bridge_runtime();
    const irr_operation_id_t active = start_delivery(rt);
    TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 7000,
                                             60000000, 30000000, 2000));
    const irr_operation_id_t queued = active + 1u;
    const uint64_t invalid_us =
        (uint64_t)IRR_TIME_NEVER + 1u; /* outside the signed domain */

    /* Reject before narrowing the timestamp; the queued entry and active work
     * must be untouched. */
    TEST_ASSERT_EQUAL_INT(IRR_CCU_STOP_REJECTED,
                          irr_ccu_runtime_stop_operation(queued, invalid_us));
    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&rt.operationStore(), queued,
                                             &entry));
    TEST_ASSERT_FALSE(entry.terminal_committed);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Delivering,
                          (int)rt.watering().phase());
    TEST_ASSERT_TRUE(rt.operationStore().ready);

    /* Safety STOP must not be suppressed by an invalid caller timestamp: use
     * the last valid instant and still cancel the queue durably. */
    irr_ccu_runtime_abort_all(invalid_us);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Aborting,
                          (int)rt.watering().phase());
    TEST_ASSERT_TRUE(irr_operation_store_get(&rt.operationStore(), queued,
                                             &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_CANCELLED, entry.view.outcome);
    TEST_ASSERT_TRUE(rt.operationStore().ready);
    complete_abort(rt, 3000);
}

static void test_runtime_fails_closed_without_operation_store(void)
{
    CcuRuntime rt;
    commission_runtime(rt);

    /* The runtime attaches an unrecovered store at construction. No durable
     * admission can be written, so the request is rejected and no valve moves. */
    TEST_ASSERT_FALSE(rt.loop().manualDeliver(0, 1, 2, 0, 5000,
                                              60000000, 30000000, 0));
    WateringCoordinator::Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None,
                          (int)rt.step(0, fb, nullptr, nullptr).kind);
    TEST_ASSERT_FALSE(rt.watering().active());
    TEST_ASSERT_FALSE(rt.operationStore().ready);
}

static void test_dispatch_intent_failure_blocks_vc_open(void)
{
    CcuRuntime rt;
    configure_operation_store(rt);
    commission_runtime(rt);
    TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 5000,
                                             60000000, 30000000, 0));

    /* Admission succeeded, but the durable intent barrier fails before the
     * first irreversible hydraulic command. */
    g_op_media.fault.fail_sync = true;
    WateringCoordinator::Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None,
                          (int)rt.step(0, fb, nullptr, nullptr).kind);
    TEST_ASSERT_FALSE(rt.operationStore().ready);
    TEST_ASSERT_FALSE(rt.operationStoreReady());
    /* A storage failure after boot revokes readiness, not just admission. */
    TEST_ASSERT_FALSE(rt.bootReady(0));
}

static void test_failed_store_reconfiguration_revokes_readiness(void)
{
    CcuRuntime rt;
    configure_operation_store(rt);
    commission_runtime(rt);
    TEST_ASSERT_TRUE(rt.bootReady(0));

    /* Reconfiguring without a medium must fence the old store and withdraw
     * readiness rather than keeping the previous pass. */
    TEST_ASSERT_FALSE(rt.configureOperationStore(nullptr, 0u, OP_REGION, 1000));
    TEST_ASSERT_FALSE(rt.operationStoreReady());
    TEST_ASSERT_FALSE(rt.bootReady(1000));
    WateringCoordinator::Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None,
                          (int)rt.step(1000, fb, nullptr, nullptr).kind);
}

static void test_recovered_pre_dispatch_admission_is_cancelled(void)
{
    reset_operation_media();
    {
        CcuRuntime first;
        TEST_ASSERT_TRUE(configure_fixture_store(first, &g_op_media, 0u,
                                                       OP_REGION, 0));
        commission_runtime(first);
        TEST_ASSERT_TRUE(first.loop().manualDeliver(0, 1, 2, 0, 5000,
                                                    60000000, 30000000, 0));
        /* Restart before any dispatch intent was written. */
    }

    CcuRuntime restarted;
    TEST_ASSERT_TRUE(configure_fixture_store(restarted, &g_op_media, 0u,
                                                       OP_REGION, 1000));
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_active_count(
                                     &restarted.operationStore()));
    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&restarted.operationStore(), 1u,
                                             &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_CANCELLED, entry.view.outcome);
    TEST_ASSERT_FALSE(restarted.watering().isInhibited(0));
}

static void test_recovered_post_dispatch_work_is_uncertain_and_inhibited(void)
{
    reset_operation_media();
    {
        CcuRuntime first;
        TEST_ASSERT_TRUE(configure_fixture_store(first, &g_op_media, 0u,
                                                       OP_REGION, 0));
        commission_runtime(first);
        TEST_ASSERT_TRUE(first.loop().manualDeliver(0, 1, 2, 0, 5000,
                                                    60000000, 30000000, 0));
        WateringCoordinator::Feedback fb;
        TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen,
                              (int)first.step(0, fb, nullptr, nullptr).kind);
    }

    CcuRuntime restarted;
    TEST_ASSERT_TRUE(configure_fixture_store(restarted, &g_op_media, 0u,
                                                       OP_REGION, 1000));
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_active_count(
                                     &restarted.operationStore()));
    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&restarted.operationStore(), 1u,
                                             &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_UNCERTAIN, entry.view.outcome);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN,
                             entry.view.common_meter_ul);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN,
                             entry.view.estimated_destination_ul);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN,
                             entry.view.uncertain_ul);
    /* Classification on recovery never fabricates a terminal event. */
    for (uint32_t i = 0u; i < restarted.operationStore().event_count; ++i) {
        TEST_ASSERT_NOT_EQUAL_UINT8(IRR_OPERATION_EVENT_OPERATION_TERMINAL,
            restarted.operationStore().events[i].event_type);
    }
    /* The durable record has no PC binding, so the shared-hazard scope is
     * unknown: every destination stays inhibited until reconciliation. */
    TEST_ASSERT_TRUE(restarted.watering().isInhibited(0));
    TEST_ASSERT_TRUE(restarted.watering().isInhibited(1));
    TEST_ASSERT_TRUE(restarted.watering().isInhibited(35));
}

static void test_uncertainty_stays_inhibited_on_a_second_restart(void)
{
    reset_operation_media();
    {
        CcuRuntime first;
        TEST_ASSERT_TRUE(configure_fixture_store(first, &g_op_media, 0u, OP_REGION, 0));
        commission_runtime(first);
        (void)start_delivery(first);
    }
    {
        CcuRuntime recovered;
        TEST_ASSERT_TRUE(configure_fixture_store(recovered, &g_op_media, 0u, OP_REGION, 1000));
        TEST_ASSERT_TRUE(recovered.watering().isInhibited(35));
    }
    CcuRuntime again;
    TEST_ASSERT_TRUE(configure_fixture_store(again, &g_op_media, 0u, OP_REGION, 2000));
    commission_runtime(again);
    TEST_ASSERT_TRUE(again.operationStore().ready); /* readable is not safe to actuate */
    TEST_ASSERT_TRUE(again.watering().isInhibited(0));
    TEST_ASSERT_TRUE(again.watering().isInhibited(35));
    TEST_ASSERT_FALSE(again.bootReady(2000));
    again.recordBootCheck(IRR_CCU_BOOT_CHECK_RECOVERY, true, 2000);
    TEST_ASSERT_TRUE(again.recoveryRequired());
    TEST_ASSERT_FALSE(again.bootReady(2000)); /* derived evidence overrides ACK */
    again.watering().clearInhibition(0); /* a RAM acknowledgement cannot clear history */
    TEST_ASSERT_FALSE(again.loop().manualDeliver(0, 1, 2, 0, 5000,
                                                60000000, 30000000, 2000));
}

static void setup_scheduled_runtime(CcuRuntime &rt)
{
    configure_operation_store(rt);
    for (uint32_t check = 1; check <= 3; check++) {
        rt.recordBootCheck(check, true, 0);
    }
    TEST_ASSERT_TRUE(rt.commissioning().addDevice(1, DeviceRole::Vc, 1));
    TEST_ASSERT_TRUE(rt.commissioning().addDevice(2, DeviceRole::Pc, 2));
    TEST_ASSERT_TRUE(rt.commissioning().bindDestination(1, 0));
    TEST_ASSERT_TRUE(rt.commissioning().bindZone(42u, 0, 2, 1, 0));
    TEST_ASSERT_TRUE(rt.commissioning().arm(1));
    TEST_ASSERT_TRUE(rt.commissioning().arm(2));
    rt.supervisor().noteLink(1, true, 0);
    rt.supervisor().noteLink(2, true, 0);
    WateringEntry entry{};
    entry.destination = 0;
    entry.vc_serial = 1;
    entry.pc_serial = 2;
    entry.volume_ul = 5000;
    entry.deadline_us = 60000000;
    entry.permit_us = 30000000;
    entry.schedule_enabled = true;
    entry.schedule.kind = IRR_RECUR_DAILY;
    entry.schedule.hour = 6;
    entry.schedule.window_minutes = 30;
    TEST_ASSERT_TRUE(rt.loop().addEntry(entry));
}

static irr_calendar_t runtime_utc_fixture(void)
{
    irr_calendar_t utc = {};
    utc.year = 2026;
    utc.month = 1;
    utc.day = 1;
    utc.hour = 4;
    utc.valid = true;
    return utc;
}

static void test_calendar_admission_uses_clock_not_uptime(void)
{
    CcuRuntime rt;
    setup_scheduled_runtime(rt);
    WateringCoordinator::Feedback fb;
    const irr_time_us now = 21600000000LL; /* six hours of uptime is not 06:00 */
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None,
                         (int)rt.step(now, fb, nullptr, nullptr).kind);
    TEST_ASSERT_EQUAL_UINT32(0, rt.loop().schedulesClaimed());
    TEST_ASSERT_FALSE(rt.watering().active());

    /* Fixture limits, not product commissioning defaults. UTC 04:00 with the
     * configured +02:00 offset is local 06:00 regardless of uptime. */
    TEST_ASSERT_TRUE(rt.configureClock(3600000000LL, 1000000, 120));
    irr_calendar_t utc = runtime_utc_fixture();
    TEST_ASSERT_TRUE(rt.syncClock(IRR_CLOCK_SRC_RTC, utc, now, 1000, 100));
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen,
                         (int)rt.step(now, fb, nullptr, nullptr).kind);
    TEST_ASSERT_EQUAL_UINT32(1, rt.loop().schedulesClaimed());
    TEST_ASSERT_EQUAL_INT64(now + 60000000, rt.watering().current().deadline);
}

static void test_expired_clock_blocks_calendar_but_not_manual_stop(void)
{
    CcuRuntime rt;
    setup_scheduled_runtime(rt);
    TEST_ASSERT_TRUE(rt.configureClock(1000000, 1000000, 120));
    irr_calendar_t utc = runtime_utc_fixture();
    TEST_ASSERT_TRUE(rt.syncClock(IRR_CLOCK_SRC_RTC, utc, 0, 1000, 0));
    WateringCoordinator::Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None,
                         (int)rt.step(2000000, fb, nullptr, nullptr).kind);
    TEST_ASSERT_EQUAL_UINT32(0, rt.loop().schedulesClaimed());

    TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 5000,
                                             60000000, 30000000, 2000000));
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen,
                         (int)rt.step(2000000, fb, nullptr, nullptr).kind);
    fb.vc_open_ack = true;
    rt.step(2001000, fb, nullptr, nullptr);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart,
                         (int)rt.step(2002000, fb, nullptr, nullptr).kind);
    rt.watering().abort(2003000);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop,
                         (int)rt.step(2003000, fb, nullptr, nullptr).kind);
    TEST_ASSERT_EQUAL_UINT32(0, rt.loop().schedulesClaimed());
}

static void test_runtime_reset_requires_new_calendar_evidence(void)
{
    CcuRuntime rt;
    TEST_ASSERT_TRUE(rt.configureClock(1000000, 1000000, 0));
    irr_calendar_t utc = runtime_utc_fixture();
    TEST_ASSERT_TRUE(rt.syncClock(IRR_CLOCK_SRC_RTC, utc, 0, 0, 0));
    TEST_ASSERT_TRUE(irr_clock_valid(&rt.clock(), 0));
    rt.noteReset(7, IRR_CLOCK_RST_WATCHDOG);
    TEST_ASSERT_FALSE(irr_clock_valid(&rt.clock(), 0));
    TEST_ASSERT_EQUAL_UINT32(7, rt.clock().boot_id);
    TEST_ASSERT_EQUAL_UINT32(1, rt.clock().restart_count);
}

static void dry_fixture_sample(void *, uint32_t, irr_time_us now_us, irr_telemetry_t *out)
{
    *out = irr_telemetry_t{100, 0, IRR_QUALITY_VALID, now_us};
}

static void check_moisture_tracking_across_unavailable_authority(bool lose_boot)
{
    CcuRuntime rt;
    configure_synthetic_flow(rt);
    configure_operation_store(rt);
    commission_runtime(rt);
    WateringEntry e{};
    e.destination = 0;
    e.vc_serial = 1;
    e.pc_serial = 2;
    e.deadline_us = 60000000;
    e.permit_us = 30000000;
    e.moisture_enabled = true;
    e.moisture = {5000, 15000, 300, 600, 30, 1000000, 0, 15000, 3, 0};
    e.moisture_sensor_serial = 1;
    TEST_ASSERT_TRUE(rt.loop().addEntry(e));
    TEST_ASSERT_TRUE(rt.configureClock(1000, 1000000, 0)); /* fixture holdover */
    irr_calendar_t utc = runtime_utc_fixture();
    TEST_ASSERT_TRUE(rt.syncClock(IRR_CLOCK_SRC_RTC, utc, 0, 0, 0));
    WateringCoordinator::Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen,
        (int)rt.step(0, fb, dry_fixture_sample, nullptr).kind);
    fb.vc_open_ack = true;
    (void)rt.step(1000, fb, dry_fixture_sample, nullptr);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart,
        (int)rt.step(2000, fb, dry_fixture_sample, nullptr).kind);
    TEST_ASSERT_FALSE(irr_clock_valid(&rt.clock(), 2000));
    fb.pc_dose_complete = true;
    fb.pc_dose_ul = 5000;
    fb.pc_dose_validity = IRR_VALIDITY_VALID;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop,
        (int)rt.step(3000, fb, dry_fixture_sample, nullptr).kind);
    fb.pc_terminal = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose,
        (int)rt.step(4000, fb, dry_fixture_sample, nullptr).kind);
    fb.vc_closed_ack = true;
    synthetic_quiet_sample(fb, 4500, 50);
    (void)rt.step(4500, fb, dry_fixture_sample, nullptr);
    synthetic_quiet_sample(fb, 5000, 50);
    (void)rt.step(5000, fb, dry_fixture_sample, nullptr);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Done, (int)rt.watering().phase());
    if (lose_boot) rt.recordBootCheck(IRR_CCU_BOOT_CHECK_CONFIG, false, 5500);
    (void)rt.step(6000, fb, dry_fixture_sample, nullptr); /* observe Done without authority */
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Idle, (int)rt.watering().phase());
    constexpr irr_time_us ready = INT64_C(1800006000);
    if (lose_boot) rt.recordBootCheck(IRR_CCU_BOOT_CHECK_CONFIG, true, ready);
    TEST_ASSERT_TRUE(rt.bootReady(ready));
    TEST_ASSERT_TRUE(rt.syncClock(IRR_CLOCK_SRC_RTC, utc, ready, 0, 0));
    rt.supervisor().noteLink(1, true, ready);
    rt.supervisor().noteLink(2, true, ready);
    (void)rt.step(ready, fb, dry_fixture_sample, nullptr);
    TEST_ASSERT_EQUAL_UINT32(2, rt.loop().dosesReleased());
}

static void test_moisture_tracks_completion_while_clock_is_unavailable(void)
{
    check_moisture_tracking_across_unavailable_authority(false);
}

static void test_moisture_tracks_completion_while_boot_is_unavailable(void)
{
    check_moisture_tracking_across_unavailable_authority(true);
}

static void test_c_bridge_reports_store_not_ready(void)
{
    /* Target mains use the bridge. Even if every boot check is recorded as a
     * pass, an unconfigured operation store keeps boot readiness false. */
    irr_ccu_runtime_record_boot(IRR_CCU_BOOT_CHECK_IDENTITY, true, 0);
    irr_ccu_runtime_record_boot(IRR_CCU_BOOT_CHECK_CONFIG, true, 0);
    irr_ccu_runtime_record_boot(IRR_CCU_BOOT_CHECK_BUS, true, 0);
    irr_ccu_runtime_record_boot(IRR_CCU_BOOT_CHECK_OPERATION_STORE, true, 0);
    TEST_ASSERT_FALSE(irr_ccu_runtime_operation_store_ready());
    TEST_ASSERT_TRUE(irr_ccu_runtime_recovery_required());
    TEST_ASSERT_FALSE(irr_ccu_runtime_boot_ready(0));
}


static void test_c_bridge_tick_propagates_pc_dose_validity(void)
{
    configure_bridge_runtime();
    CcuRuntime &rt = bridge_runtime();
    const irr_operation_id_t op = start_delivery(rt);

    uint32_t serial = 0;
    uint64_t lease = 0;
    irr_ccu_order_t order{};

    TEST_ASSERT_EQUAL_INT(
        IRR_CCU_WC_NONE,
        irr_ccu_runtime_tick(3000, false, false, false, false, false, 0,
                             (uint8_t)IRR_VALIDITY_UNKNOWN, &serial, &lease,
                             &order));
    TEST_ASSERT_EQUAL_INT(
        IRR_CCU_WC_PCSTOP,
        irr_ccu_runtime_tick(4000, false, false, false, false, true, 5000,
                             (uint8_t)IRR_VALIDITY_VALID, &serial, &lease,
                             &order));
    TEST_ASSERT_EQUAL_INT(
        IRR_CCU_WC_VCCLOSE,
        irr_ccu_runtime_tick(5000, false, false, true, false, true, 5000,
                             (uint8_t)IRR_VALIDITY_VALID, &serial, &lease,
                             &order));
    TEST_ASSERT_EQUAL_INT(
        IRR_CCU_WC_NONE,
        irr_ccu_runtime_tick(6000, false, true, true, false, true, 5000,
                             (uint8_t)IRR_VALIDITY_VALID, &serial, &lease,
                             &order));
    TEST_ASSERT_EQUAL_INT(
        IRR_CCU_WC_NONE,
        irr_ccu_runtime_tick(7000, false, true, true, false, true, 5000,
                             (uint8_t)IRR_VALIDITY_VALID, &serial, &lease,
                             &order));
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Idle,
                          (int)rt.watering().phase());

    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&rt.operationStore(), op, &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);
    /* The legacy C bridge carries no post-stop flow observation. A valid
     * measured dose is retained, but cannot manufacture hydraulic proof. */
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_UNCERTAIN, entry.view.outcome);
    TEST_ASSERT_EQUAL_UINT64(5000u, entry.view.common_meter_ul);
    TEST_ASSERT_EQUAL_INT(IRR_ISOLATION_ELECTRICAL, entry.view.isolation_quality);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN, entry.view.uncertain_ul);
    irr_budget_t budget{};
    TEST_ASSERT_TRUE(rt.budgetSnapshot(budget));
    TEST_ASSERT_EQUAL_UINT64(5000u, budget.lifetime_consumed_ul);
    TEST_ASSERT_FALSE(budget.tank_known);
    TEST_ASSERT_TRUE(rt.recoveryRequired());
}

static void test_c_bridge_tick_keeps_invalid_pc_dose_unknown(void)
{
    configure_bridge_runtime();
    CcuRuntime &rt = bridge_runtime();
    const irr_operation_id_t op = start_delivery(rt);

    uint32_t serial = 0;
    uint64_t lease = 0;
    irr_ccu_order_t order{};

    TEST_ASSERT_EQUAL_INT(
        IRR_CCU_WC_PCSTOP,
        irr_ccu_runtime_tick(4000, false, false, false, false, true, 5000,
                             (uint8_t)IRR_VALIDITY_INVALID, &serial, &lease,
                             &order));
    TEST_ASSERT_EQUAL_INT(
        IRR_CCU_WC_VCCLOSE,
        irr_ccu_runtime_tick(5000, false, false, true, false, true, 5000,
                             (uint8_t)IRR_VALIDITY_INVALID, &serial, &lease,
                             &order));
    TEST_ASSERT_EQUAL_INT(
        IRR_CCU_WC_NONE,
        irr_ccu_runtime_tick(6000, false, true, true, false, true, 5000,
                             (uint8_t)IRR_VALIDITY_INVALID, &serial, &lease,
                             &order));
    TEST_ASSERT_EQUAL_INT(
        IRR_CCU_WC_NONE,
        irr_ccu_runtime_tick(7000, false, true, true, false, true, 5000,
                             (uint8_t)IRR_VALIDITY_INVALID, &serial, &lease,
                             &order));
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Idle,
                          (int)rt.watering().phase());

    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&rt.operationStore(), op, &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_UNCERTAIN, entry.view.outcome);
    TEST_ASSERT_TRUE(irr_ccu_runtime_operation_store_ready());
    TEST_ASSERT_TRUE(irr_ccu_runtime_recovery_required());
    TEST_ASSERT_FALSE(irr_ccu_runtime_boot_ready(7000));
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN,
                             entry.view.common_meter_ul);
}


static void test_c_bridge_tick_fault_with_completion_is_uncertain(void)
{
    configure_bridge_runtime();
    CcuRuntime &rt = bridge_runtime();
    const irr_operation_id_t op = start_delivery(rt);

    uint32_t serial = 0;
    uint64_t lease = 0;
    irr_ccu_order_t order{};

    TEST_ASSERT_EQUAL_INT(
        IRR_CCU_WC_NONE,
        irr_ccu_runtime_tick(3000, false, false, false, false, false, 0,
                             (uint8_t)IRR_VALIDITY_UNKNOWN, &serial, &lease,
                             &order));

    /* Fault plus dose-complete must not be treated as a successful finish. */
    TEST_ASSERT_EQUAL_INT(
        IRR_CCU_WC_VCCLOSE,
        irr_ccu_runtime_tick(4000, false, false, true, true, true, 5000,
                             (uint8_t)IRR_VALIDITY_VALID, &serial, &lease,
                             &order));
    TEST_ASSERT_EQUAL_INT(
        IRR_CCU_WC_NONE,
        irr_ccu_runtime_tick(5000, false, true, true, true, true, 5000,
                             (uint8_t)IRR_VALIDITY_VALID, &serial, &lease,
                             &order));
    TEST_ASSERT_EQUAL_INT(
        IRR_CCU_WC_NONE,
        irr_ccu_runtime_tick(6000, false, true, true, true, true, 5000,
                             (uint8_t)IRR_VALIDITY_VALID, &serial, &lease,
                             &order));
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Idle,
                          (int)rt.watering().phase());

    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&rt.operationStore(), op, &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_UNCERTAIN, entry.view.outcome);
    TEST_ASSERT_EQUAL_UINT64(5000u, entry.view.common_meter_ul);
}

static void test_recovery_gate_drains_idle_queue_and_handles_cancel_failure(void)
{
    for (unsigned fail = 0; fail < 2u; ++fail) {
        CcuRuntime rt;
        configure_operation_store(rt);
        commission_runtime(rt);
        TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 5000,
                                                 60000000, 30000000, 0));
        TEST_ASSERT_FALSE(rt.watering().active());
        irr_operation_admission_t external{};
        external.request.trigger = IRR_OP_TRIGGER_MAINTENANCE;
        external.request.zone_id = 99u;
        external.request.requested_volume_ul = 100u;
        external.request.window_start_us = IRR_TIME_NEVER;
        external.request.window_close_us = IRR_TIME_NEVER;
        external.request.expiry_us = 10000000;
        external.binding = {4u, 3u, 0u};
        /* Test-only independent draw injection. Keep product owner access
         * read-only instead of adding a public storage-mutation escape hatch. */
        auto *journal_owner = const_cast<irr_operation_store_t *>(&rt.operationStore());
        irr_operation_id_t id;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_admit(journal_owner, &external, 1000, &id, nullptr));
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_dispatch_intent(journal_owner, id,
                                                 IRR_OP_PHASE_OPENING, 1000, nullptr));
        irr_operation_result_t uncertain{};
        uncertain.id = id;
        uncertain.outcome = IRR_OP_OUTCOME_UNCERTAIN;
        uncertain.common_meter_ul = IRR_OPERATION_VOLUME_UNKNOWN;
        uncertain.estimated_destination_ul = IRR_OPERATION_VOLUME_UNKNOWN;
        uncertain.uncertain_ul = IRR_OPERATION_VOLUME_UNKNOWN;
        uncertain.finished_us = 2000;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_finish(journal_owner, &uncertain, nullptr));
        g_op_media.fault.fail_sync = fail != 0u;
        WateringCoordinator::Feedback fb;
        TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None,
            (int)rt.step(3000, fb, nullptr, nullptr).kind);
        TEST_ASSERT_FALSE(rt.bootReady(3000));
        irr_operation_store_entry_t queued;
        TEST_ASSERT_TRUE(irr_operation_store_get(&rt.operationStore(), 1u, &queued));
        TEST_ASSERT_EQUAL_INT(fail == 0u, queued.terminal_committed);
        TEST_ASSERT_TRUE(rt.recoveryRequired());
        TEST_ASSERT_EQUAL_INT(fail == 0u, rt.operationStoreReady());
        TEST_ASSERT_TRUE(rt.watering().isInhibited(35));
    }
}

static void test_unconfigured_startup_does_not_poison_clean_commissioning(void)
{
    CcuRuntime rt;
    WateringCoordinator::Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None,
        (int)rt.step(0, fb, nullptr, nullptr).kind);
    configure_operation_store(rt);
    commission_runtime(rt);
    TEST_ASSERT_TRUE(rt.bootReady(0));
    TEST_ASSERT_FALSE(rt.recoveryRequired());
    TEST_ASSERT_FALSE(rt.watering().isInhibited(0));
    TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 5000,
                                            60000000, 30000000, 0));
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen,
        (int)rt.step(0, fb, nullptr, nullptr).kind);
}

static void test_boot_recovery_requests_stop_before_readiness(void)
{
    reset_operation_media();
    {
        CcuRuntime first;
        TEST_ASSERT_TRUE(configure_fixture_store(first, &g_op_media, 0u, OP_REGION, 0));
        commission_runtime(first);
        (void)start_delivery(first);
    }
    CcuRuntime restarted;
    TEST_ASSERT_TRUE(configure_fixture_store(restarted, &g_op_media, 0u, OP_REGION, 3000));
    TEST_ASSERT_TRUE(restarted.commissioning().addDevice(1, DeviceRole::Vc, 1));
    TEST_ASSERT_TRUE(restarted.commissioning().addDevice(2, DeviceRole::Pc, 2));
    WateringCoordinator::Feedback fb;
    TEST_ASSERT_FALSE(restarted.bootReady(3000));
    WcCommand cmd = restarted.step(3000, fb, nullptr, nullptr);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop, (int)cmd.kind);
    TEST_ASSERT_EQUAL_UINT32(2u, cmd.serial);
    TEST_ASSERT_TRUE(restarted.recoveryCommandsPending());
    TEST_ASSERT_EQUAL_UINT64(1u, restarted.commandRequest().operation_id);
    TEST_ASSERT_EQUAL_UINT64(42u, restarted.commandRequest().zone_id);
    TEST_ASSERT_EQUAL_INT(kNoDestination, restarted.commandRequest().destination);
    TEST_ASSERT_EQUAL_INT64(0, restarted.commandRequest().pc_permit_us);
    TEST_ASSERT_TRUE(restarted.acceptsStatusFrom(2, IRR_MSG_PC_STATUS_ACK, 1u));
    TEST_ASSERT_FALSE(restarted.acceptsStatusFrom(2, IRR_MSG_PC_STATUS_ACK, 2u));
    TEST_ASSERT_FALSE(restarted.acceptsStatusFrom(1, IRR_MSG_PC_STATUS_ACK, 1u));
    TEST_ASSERT_FALSE(restarted.acceptsStatusFrom(1, IRR_MSG_STATUS_ACK));
    uint32_t records = restarted.operationStore().journal.count;
    fb.pc_terminal = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None,
        (int)restarted.step(3500, fb, nullptr, nullptr).kind); /* no identity, no ACK */
    TEST_ASSERT_TRUE(restarted.noteRecoveryStatus(2, IRR_MSG_PC_STATUS_ACK, 1u, true, false));
    cmd = restarted.step(4000, fb, nullptr, nullptr);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose, (int)cmd.kind);
    TEST_ASSERT_EQUAL_UINT32(1u, cmd.serial);
    TEST_ASSERT_TRUE(restarted.acceptsStatusFrom(1, IRR_MSG_STATUS_ACK));
    fb.vc_closed_ack = true;
    TEST_ASSERT_TRUE(restarted.noteRecoveryStatus(1, IRR_MSG_STATUS_ACK, 0u, true, false));
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None,
        (int)restarted.step(5000, fb, nullptr, nullptr).kind);
    TEST_ASSERT_FALSE(restarted.recoveryCommandsPending());
    TEST_ASSERT_TRUE(restarted.recoveryRequired());
    TEST_ASSERT_FALSE(restarted.bootReady(5000));
    TEST_ASSERT_EQUAL_UINT32(records, restarted.operationStore().journal.count);
    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&restarted.operationStore(), 1u, &entry));
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN, entry.view.common_meter_ul);
}

static void interrupted_recovery_fixture(bool vcless = false)
{
    reset_operation_media();
    CcuRuntime first;
    TEST_ASSERT_TRUE(configure_fixture_store(first, &g_op_media, 0u, OP_REGION, 0));
    commission_runtime(first);
    if (!vcless) {
        (void)start_delivery(first);
    } else {
        TEST_ASSERT_TRUE(first.commissioning().bindZone(73u, 4, 2, 0, 2));
        TEST_ASSERT_TRUE(first.loop().manualDeliver(4, 0, 2, 2, 5000,
                                                    60000000, 30000000, 0));
        WateringCoordinator::Feedback fb;
        (void)first.step(0, fb, nullptr, nullptr);
        TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart,
            (int)first.step(1000, fb, nullptr, nullptr).kind);
    }
}

static void test_boot_recovery_timeout_boundaries_and_busy_reconfigure(void)
{
    interrupted_recovery_fixture();
    CcuRuntime rt;
    TEST_ASSERT_TRUE(configure_fixture_store(rt, &g_op_media, 0u, OP_REGION, 3000));
    TEST_ASSERT_TRUE(rt.commissioning().addDevice(1, DeviceRole::Vc, 1));
    TEST_ASSERT_TRUE(rt.commissioning().addDevice(2, DeviceRole::Pc, 2));
    TEST_ASSERT_FALSE(rt.configureOperationStore(nullptr, 0u, 0u, 3000));
    TEST_ASSERT_TRUE(rt.operationStoreReady()); /* pending targets were not discarded */
    WateringCoordinator::Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop,
        (int)rt.step(3000, fb, nullptr, nullptr).kind);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None,
        (int)rt.step(-1, fb, nullptr, nullptr).kind);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None,
        (int)rt.step(IRR_TIME_NEVER, fb, nullptr, nullptr).kind);
    irr_time_us close = 3000 + WateringCoordinator::kPcTerminalTimeoutUs;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None,
        (int)rt.step(close - 1, fb, nullptr, nullptr).kind);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose,
        (int)rt.step(close, fb, nullptr, nullptr).kind);
    irr_time_us end = close + WateringCoordinator::kVcCloseTimeoutUs;
    (void)rt.step(end - 1, fb, nullptr, nullptr);
    TEST_ASSERT_TRUE(rt.recoveryCommandsPending());
    (void)rt.step(end, fb, nullptr, nullptr);
    TEST_ASSERT_FALSE(rt.recoveryCommandsPending());
    TEST_ASSERT_TRUE(rt.recoveryRequired());
    TEST_ASSERT_TRUE(configure_fixture_store(rt, &g_op_media, 0u, OP_REGION, end));
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop,
        (int)rt.step(end, fb, nullptr, nullptr).kind); /* explicit retry, not re-enable */
}

static void test_unroutable_recovery_exhausts_without_skipping_known_valve(void)
{
    for (unsigned inventory = 0; inventory < 5u; ++inventory) {
        interrupted_recovery_fixture();
        CcuRuntime rt;
        TEST_ASSERT_TRUE(configure_fixture_store(rt, &g_op_media, 0u, OP_REGION, 0));
        if (inventory != 4u)
            TEST_ASSERT_TRUE(rt.commissioning().addDevice(1, DeviceRole::Vc, 1));
        if (inventory == 1u) /* wrong-role PC */
            TEST_ASSERT_TRUE(rt.commissioning().addDevice(2, DeviceRole::Vc, 2));
        if (inventory == 2u) {
            TEST_ASSERT_TRUE(rt.commissioning().addDevice(2, DeviceRole::Pc, 2));
            TEST_ASSERT_TRUE(rt.commissioning().replaceDevice(2, 5, 3));
        }
        if (inventory == 3u) {
            TEST_ASSERT_TRUE(rt.commissioning().addDevice(2, DeviceRole::Pc, 2));
            TEST_ASSERT_TRUE(rt.commissioning().addDevice(5, DeviceRole::Pc, 2));
        }
        WateringCoordinator::Feedback fb;
        TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None,
            (int)rt.step(0, fb, nullptr, nullptr).kind);
        WcCommand cmd = rt.step(WateringCoordinator::kPcTerminalTimeoutUs, fb, nullptr, nullptr);
        TEST_ASSERT_EQUAL_INT((int)(inventory == 4u ? WcCmdKind::None : WcCmdKind::VcClose),
                              (int)cmd.kind);
        (void)rt.step(WateringCoordinator::kPcTerminalTimeoutUs +
                       WateringCoordinator::kVcCloseTimeoutUs, fb, nullptr, nullptr);
        TEST_ASSERT_FALSE(rt.recoveryCommandsPending());
        TEST_ASSERT_TRUE(rt.recoveryRequired());
        TEST_ASSERT_FALSE(rt.bootReady(4000000));
    }
}

static void test_recovery_vcless_and_failed_reconciliation_write(void)
{
    for (unsigned fail = 0; fail < 3u; ++fail) {
        interrupted_recovery_fixture(true);
        irr_journal_t observed{};
        irr_journal_init(&observed, &g_op_media, 0u, OP_REGION);
        (void)irr_journal_recover(&observed);
        if (fail == 1u) g_op_media.fault.fail_write_off = observed.head; /* durable REBASE barrier */
        struct SyncContext { irr_media_t *media; unsigned calls; } context{&g_op_media, 0u};
        const irr_media_ops_t ops{
            [](void *c, uint32_t off, uint8_t *dst, uint32_t len) {
                return irr_media_read(static_cast<SyncContext *>(c)->media, off, dst, len);
            },
            [](void *c, uint32_t off, const uint8_t *src, uint32_t len) {
                return irr_media_write(static_cast<SyncContext *>(c)->media, off, src, len);
            },
            [](void *c, uint32_t off, uint32_t len) {
                return irr_media_erase(static_cast<SyncContext *>(c)->media, off, len);
            },
            [](void *c) {
                auto *ctx = static_cast<SyncContext *>(c);
                return ++ctx->calls == 2u ? IRR_MEDIA_ERR_FAULT : irr_media_sync(ctx->media);
            }
        };
        irr_media_t sync_failure;
        TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_init_backend(&sync_failure,
            IRR_MEDIA_FRAM, &ops, &context, OP_REGION, 1u));
        CcuRuntime rt;
        TEST_ASSERT_EQUAL_INT(fail == 0u,
            configure_fixture_store(rt, fail == 2u ? &sync_failure : &g_op_media,
                                         0u, OP_REGION, 2000));
        if (fail == 2u) TEST_ASSERT_EQUAL_UINT(2u, context.calls);
        TEST_ASSERT_TRUE(rt.commissioning().addDevice(2, DeviceRole::Pc, 2));
        WateringCoordinator::Feedback fb;
        TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop,
            (int)rt.step(2000, fb, nullptr, nullptr).kind);
        TEST_ASSERT_EQUAL_UINT8(2u, rt.commandRequest().valve_index);
        fb.pc_terminal = true;
        TEST_ASSERT_TRUE(rt.noteRecoveryStatus(2, IRR_MSG_PC_STATUS_ACK, 1u, true, false));
        TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None,
            (int)rt.step(3000, fb, nullptr, nullptr).kind);
        TEST_ASSERT_FALSE(rt.recoveryCommandsPending());
        TEST_ASSERT_TRUE(rt.recoveryRequired());
        TEST_ASSERT_FALSE(rt.bootReady(3000));
        irr_fault_reset(&g_op_media.fault);
    }
}

static void two_interrupted_recovery_fixture(void)
{
    reset_operation_media();
    irr_operation_store_t additional;
    irr_operation_budget_t workspace{};
    irr_operation_store_init(&additional, &g_op_media, 0u, OP_REGION);
    TEST_ASSERT_TRUE(irr_operation_store_set_budget_workspace(&additional, &workspace));
    TEST_ASSERT_TRUE(irr_operation_store_require_budget(&additional, true));
    TEST_ASSERT_TRUE(irr_operation_store_require_identity(&additional, &g_storage_identity));
    TEST_ASSERT_TRUE(irr_operation_store_require_run_guard(&additional));
    (void)irr_operation_store_recover(&additional);
    const auto profile = irr_test_budget_profile();
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_configure_budget(&additional, &profile, true));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_reconcile_tank(&additional, IRR_TEST_BUDGET_INVENTORY_UL, 3000, true));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_open_run_guard(&additional, 3000, nullptr));
    irr_operation_admission_t admission{};
    admission.request.trigger = IRR_OP_TRIGGER_MANUAL;
    admission.request.zone_id = 42u;
    admission.request.requested_volume_ul = 100u;
    admission.request.window_start_us = IRR_TIME_NEVER;
    admission.request.window_close_us = IRR_TIME_NEVER;
    admission.request.expiry_us = 60000000;
    /* Isolated store fixture: create two independent live intents before loss,
     * without mutating or bypassing a recovered-operation gate. */
    for (uint32_t i = 0; i < 2u; ++i) {
        admission.request.zone_id = i == 0u ? 42u : 73u;
        admission.binding = {2u + i * 2u, 1u + i * 2u, (uint8_t)i};
        irr_operation_id_t id;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_admit(&additional, &admission, 3000, &id, nullptr));
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_dispatch_intent(&additional, id, IRR_OP_PHASE_OPENING, 3000, nullptr));
    }
}

static void test_recovery_events_correlate_earlier_outstanding_targets(void)
{
    two_interrupted_recovery_fixture();
    CcuRuntime rt;
    TEST_ASSERT_TRUE(configure_fixture_store(rt, &g_op_media, 0u, OP_REGION, 4000));
    for (uint32_t serial = 1; serial <= 4; ++serial)
        TEST_ASSERT_TRUE(rt.commissioning().addDevice(serial,
            serial % 2u ? DeviceRole::Vc : DeviceRole::Pc, serial));
    WateringCoordinator::Feedback fb;
    TEST_ASSERT_EQUAL_UINT32(2u, rt.step(4000, fb, nullptr, nullptr).serial);
    TEST_ASSERT_EQUAL_UINT32(4u, rt.step(5000, fb, nullptr, nullptr).serial);
    TEST_ASSERT_EQUAL_UINT64(2u, rt.commandRequest().operation_id);
    TEST_ASSERT_FALSE(rt.noteRecoveryStatus(4, IRR_MSG_PC_STATUS_ACK, 1u, true, false));
    TEST_ASSERT_FALSE(rt.noteRecoveryStatus(2, IRR_MSG_PC_STATUS_ACK, 2u, true, false));
    TEST_ASSERT_TRUE(rt.noteRecoveryStatus(2, IRR_MSG_PC_STATUS_ACK, 1u, true, false));
    WcCommand cmd = rt.step(6000, fb, nullptr, nullptr);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose, (int)cmd.kind);
    TEST_ASSERT_EQUAL_UINT32(1u, cmd.serial);
    TEST_ASSERT_EQUAL_UINT64(1u, rt.commandRequest().operation_id);
    TEST_ASSERT_TRUE(rt.noteRecoveryStatus(4, IRR_MSG_PC_STATUS_ACK, 2u, true, false));
    cmd = rt.step(7000, fb, nullptr, nullptr);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose, (int)cmd.kind);
    TEST_ASSERT_EQUAL_UINT32(3u, cmd.serial);
    TEST_ASSERT_TRUE(rt.noteRecoveryStatus(1, IRR_MSG_STATUS_ACK, 0u, true, false));
    TEST_ASSERT_TRUE(rt.noteRecoveryStatus(3, IRR_MSG_STATUS_ACK, 0u, true, false));
    (void)rt.step(8000, fb, nullptr, nullptr);
    TEST_ASSERT_FALSE(rt.recoveryCommandsPending());
    TEST_ASSERT_TRUE(rt.recoveryRequired());
}

static void test_c_bridge_recovery_serializes_original_operation(void)
{
    two_interrupted_recovery_fixture();
    CcuRuntime &rt = bridge_runtime();
    /* Simulate owner power loss, retaining only the synthetic journal bytes. */
    rt.~CcuRuntime();
    new (&rt) CcuRuntime();
    TEST_ASSERT_TRUE(irr_ccu_runtime_configure_storage_identity(g_storage_identity.bytes,
                                                                sizeof(g_storage_identity.bytes)));
    TEST_ASSERT_TRUE(rt.configureBudgetProfile(irr_test_budget_profile(), false));
    TEST_ASSERT_TRUE(rt.configureCommonMeter(true));
    TEST_ASSERT_TRUE(irr_ccu_runtime_configure_operation_store(&g_op_media, 0u, OP_REGION, 3000));
    TEST_ASSERT_EQUAL_INT(1, irr_ccu_runtime_add_device(1, 0, 1));
    TEST_ASSERT_EQUAL_INT(1, irr_ccu_runtime_add_device(2, 1, 2));
    TEST_ASSERT_EQUAL_INT(1, irr_ccu_runtime_add_device(3, 0, 3));
    TEST_ASSERT_EQUAL_INT(1, irr_ccu_runtime_add_device(4, 1, 4));
    irr_ccu_order_t order{};
    uint32_t serial = 0;
    uint64_t lease = 99u;
    TEST_ASSERT_EQUAL_INT(IRR_CCU_WC_PCSTOP,
        irr_ccu_runtime_tick(3000, false, false, false, false, false, 0,
            IRR_VALIDITY_UNKNOWN, &serial, &lease, &order));
    TEST_ASSERT_EQUAL_UINT32(2u, serial);
    TEST_ASSERT_EQUAL_UINT64(1u, order.operation_id);
    TEST_ASSERT_EQUAL_INT64(0, order.permit_us); /* no new permission */
    TEST_ASSERT_EQUAL_UINT64(0u, lease);
    TEST_ASSERT_EQUAL_INT(IRR_CCU_WC_PCSTOP,
        irr_ccu_runtime_tick(4000, false, false, false, false, false, 0,
            IRR_VALIDITY_UNKNOWN, &serial, &lease, &order));
    TEST_ASSERT_EQUAL_UINT32(4u, serial);
    TEST_ASSERT_EQUAL_UINT64(2u, order.operation_id);
    TEST_ASSERT_EQUAL_UINT8(1u, order.valve_index);
    TEST_ASSERT_EQUAL_INT64(0, order.permit_us);
    TEST_ASSERT_TRUE(irr_ccu_runtime_note_recovery_status(2, IRR_MSG_PC_STATUS_ACK, 1u, true, false));
    TEST_ASSERT_EQUAL_INT(IRR_CCU_WC_VCCLOSE,
        irr_ccu_runtime_tick(5000, false, false, false, false, false, 0,
            IRR_VALIDITY_UNKNOWN, &serial, &lease, &order));
    TEST_ASSERT_EQUAL_UINT32(1u, serial);
    TEST_ASSERT_EQUAL_UINT64(1u, order.operation_id);
    TEST_ASSERT_TRUE(irr_ccu_runtime_note_recovery_status(4, IRR_MSG_PC_STATUS_ACK, 2u, true, false));
    TEST_ASSERT_EQUAL_INT(IRR_CCU_WC_VCCLOSE,
        irr_ccu_runtime_tick(6000, false, false, false, false, false, 0,
            IRR_VALIDITY_UNKNOWN, &serial, &lease, &order));
    TEST_ASSERT_EQUAL_UINT32(3u, serial);
    TEST_ASSERT_EQUAL_UINT64(2u, order.operation_id);
    TEST_ASSERT_TRUE(irr_ccu_runtime_note_recovery_status(1, IRR_MSG_STATUS_ACK, 0u, true, false));
    TEST_ASSERT_TRUE(irr_ccu_runtime_note_recovery_status(3, IRR_MSG_STATUS_ACK, 0u, true, false));
    (void)irr_ccu_runtime_tick(7000, false, false, false, false, false, 0,
        IRR_VALIDITY_UNKNOWN, &serial, &lease, &order);
    TEST_ASSERT_TRUE(irr_ccu_runtime_recovery_required());
    TEST_ASSERT_FALSE(rt.recoveryCommandsPending());
    TEST_ASSERT_FALSE(irr_ccu_runtime_boot_ready(7000));
}

static void test_boot_recovery_uses_marked_terminal_but_not_guessed_legacy_binding(void)
{
    interrupted_recovery_fixture();
    irr_operation_store_t reconciled;
    irr_operation_budget_t workspace{};
    irr_operation_store_init(&reconciled, &g_op_media, 0u, OP_REGION);
    TEST_ASSERT_TRUE(irr_operation_store_set_budget_workspace(&reconciled, &workspace));
    (void)irr_operation_store_recover(&reconciled);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_rebase_budget(&reconciled, 3000));
    irr_operation_result_t failed{};
    failed.id = 1u;
    failed.outcome = IRR_OP_OUTCOME_FAILED;
    failed.isolation_quality = IRR_ISOLATION_MECHANICAL;
    failed.finished_us = 3000;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_finish(&reconciled, &failed, nullptr));
    CcuRuntime marked;
    TEST_ASSERT_TRUE(configure_fixture_store(marked, &g_op_media, 0u, OP_REGION, 4000));
    TEST_ASSERT_TRUE(marked.commissioning().addDevice(1, DeviceRole::Vc, 1));
    TEST_ASSERT_TRUE(marked.commissioning().addDevice(2, DeviceRole::Pc, 2));
    WateringCoordinator::Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop,
        (int)marked.step(4000, fb, nullptr, nullptr).kind);

    reset_operation_media();
    irr_journal_t journal;
    irr_journal_init(&journal, &g_op_media, 0u, OP_REGION);
    (void)irr_journal_recover(&journal);
    auto put = [](uint8_t *out, uint64_t value) {
        for (unsigned i = 0; i < 8u; ++i) out[i] = (uint8_t)(value >> (8u * i));
    };
    uint8_t admission[62] = {1u, IRR_OP_TRIGGER_MANUAL};
    put(admission + 2, 1u);
    put(admission + 10, 1u);
    put(admission + 22, 5000u);
    put(admission + 38, IRR_TIME_NEVER);
    put(admission + 46, 60000000u);
    TEST_ASSERT_NOT_EQUAL_UINT64(0u, irr_journal_append(&journal,
        IRR_JOURNAL_KIND_OP_ADMIT, admission, sizeof(admission)));
    uint8_t dispatch[18] = {1u};
    put(dispatch + 1, 1u);
    dispatch[9] = IRR_OP_PHASE_OPENING;
    put(dispatch + 10, 1000u);
    TEST_ASSERT_NOT_EQUAL_UINT64(0u, irr_journal_append(&journal,
        IRR_JOURNAL_KIND_OP_DISPATCH_INTENT, dispatch, sizeof(dispatch)));
    CcuRuntime legacy;
    TEST_ASSERT_FALSE(configure_fixture_store(legacy, &g_op_media, 0u, OP_REGION, 2000));
    commission_runtime(legacy);
    TEST_ASSERT_FALSE(legacy.recoveryCommandsPending());
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None,
        (int)legacy.step(2000, fb, nullptr, nullptr).kind);
    TEST_ASSERT_TRUE(legacy.recoveryRequired()); /* no inferred PC/VC from current config */
    TEST_ASSERT_FALSE(legacy.bootReady(2000));
}

static void test_store_reconfiguration_cannot_drop_live_or_queued_work(void)
{
    for (unsigned active = 0; active < 2u; ++active) {
        CcuRuntime rt;
        configure_operation_store(rt);
        commission_runtime(rt);
        if (active) (void)start_delivery(rt);
        else TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 5000,
                                                       60000000, 30000000, 0));
        uint32_t records = rt.operationStore().journal.count;
        TEST_ASSERT_FALSE(rt.configureOperationStore(nullptr, 0u, 0u, 3000));
        TEST_ASSERT_TRUE(rt.operationStoreReady());
        TEST_ASSERT_EQUAL_UINT32(records, rt.operationStore().journal.count);
        if (active) {
            TEST_ASSERT_EQUAL_INT((int)CcuRuntime::StopOperationResult::ActiveStopAccepted,
                (int)rt.stopOperation(1u, 3000));
            WateringCoordinator::Feedback fb;
            TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop,
                (int)rt.step(3000, fb, nullptr, nullptr).kind);
        } else {
            TEST_ASSERT_TRUE(rt.watering().hasQueuedWork());
            WateringCoordinator::Feedback fb;
            TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen,
                (int)rt.step(3000, fb, nullptr, nullptr).kind);
        }
    }
}

static void test_recovery_clock_horizon_never_grants_a_new_lease(void)
{
    interrupted_recovery_fixture();
    CcuRuntime rt;
    constexpr irr_time_us horizon = IRR_TIME_NEVER - 1;
    TEST_ASSERT_TRUE(configure_fixture_store(rt, &g_op_media, 0u, OP_REGION, horizon));
    TEST_ASSERT_TRUE(rt.commissioning().addDevice(1, DeviceRole::Vc, 1));
    TEST_ASSERT_TRUE(rt.commissioning().addDevice(2, DeviceRole::Pc, 2));
    WateringCoordinator::Feedback fb;
    WcCommand stop = rt.step(horizon, fb, nullptr, nullptr);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop, (int)stop.kind);
    TEST_ASSERT_EQUAL_INT64(0, rt.commandRequest().pc_permit_us);
    WcCommand close = rt.step(horizon, fb, nullptr, nullptr);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose, (int)close.kind);
    (void)rt.step(horizon, fb, nullptr, nullptr);
    TEST_ASSERT_FALSE(rt.recoveryCommandsPending());
    TEST_ASSERT_TRUE(rt.recoveryRequired());
    TEST_ASSERT_FALSE(rt.bootReady(horizon));
}

static void test_late_recovery_routes_do_not_restart_expired_waits(void)
{
    for (int delta = -1; delta <= 1; ++delta) {
        interrupted_recovery_fixture();
        CcuRuntime pc;
        TEST_ASSERT_TRUE(configure_fixture_store(pc, &g_op_media, 0u, OP_REGION, 0));
        TEST_ASSERT_TRUE(pc.commissioning().addDevice(1, DeviceRole::Vc, 1));
        WateringCoordinator::Feedback fb;
        (void)pc.step(0, fb, nullptr, nullptr);
        TEST_ASSERT_TRUE(pc.commissioning().addDevice(2, DeviceRole::Pc, 2));
        irr_time_us now = WateringCoordinator::kPcTerminalTimeoutUs + delta;
        TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop,
            (int)pc.step(now, fb, nullptr, nullptr).kind);
        if (delta < 0) {
            TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None,
                (int)pc.step(now + WateringCoordinator::kPcTerminalTimeoutUs - 1,
                              fb, nullptr, nullptr).kind);
            now += WateringCoordinator::kPcTerminalTimeoutUs;
        }
        TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose,
            (int)pc.step(now, fb, nullptr, nullptr).kind);
        TEST_ASSERT_TRUE(pc.recoveryRequired());

        interrupted_recovery_fixture();
        CcuRuntime vc;
        TEST_ASSERT_TRUE(configure_fixture_store(vc, &g_op_media, 0u, OP_REGION, 0));
        TEST_ASSERT_TRUE(vc.commissioning().addDevice(2, DeviceRole::Pc, 2));
        (void)vc.step(0, fb, nullptr, nullptr);
        TEST_ASSERT_TRUE(vc.noteRecoveryStatus(2, IRR_MSG_PC_STATUS_ACK, 1u, true, false));
        (void)vc.step(1, fb, nullptr, nullptr); /* start missing-VC route wait */
        TEST_ASSERT_TRUE(vc.commissioning().addDevice(1, DeviceRole::Vc, 1));
        now = 1 + WateringCoordinator::kVcCloseTimeoutUs + delta;
        TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose,
            (int)vc.step(now, fb, nullptr, nullptr).kind);
        TEST_ASSERT_EQUAL_INT(delta < 0, vc.recoveryCommandsPending());
        TEST_ASSERT_TRUE(vc.recoveryRequired());
    }
}

static void test_runtime_identity_is_independent_and_store_attachment_is_permanent(void)
{
    reset_operation_media();
    CcuRuntime rt;
    TEST_ASSERT_FALSE(rt.configureOperationStore(&g_op_media, 0u, OP_REGION, 0));
    TEST_ASSERT_FALSE(rt.operationStoreReady());
    TEST_ASSERT_TRUE(rt.configureStorageIdentity(g_storage_identity));
    TEST_ASSERT_TRUE(rt.configureStorageIdentity(g_storage_identity));
    irr_operation_store_identity_t wrong = g_storage_identity;
    wrong.bytes[0] ^= 0x80u;
    TEST_ASSERT_FALSE(rt.configureStorageIdentity(wrong));
    TEST_ASSERT_TRUE(rt.configureBudgetProfile(irr_test_budget_profile(), true));
    TEST_ASSERT_TRUE(rt.configureOperationStore(&g_op_media, 0u, OP_REGION, 0));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        rt.reconcileBudgetInventory(IRR_TEST_BUDGET_INVENTORY_UL, 0, true));
    commission_runtime(rt);
    for (uint32_t id = 1; id <= 3; ++id) rt.recordBootCheck(id, true, 0);
    TEST_ASSERT_TRUE(rt.beginControlRun(0));
    TEST_ASSERT_TRUE(rt.bootReady(0));
    irr_operation_store_t bare;
    irr_operation_budget_t bare_workspace{};
    irr_operation_store_init(&bare, &g_op_media, 0u, OP_REGION);
    TEST_ASSERT_TRUE(irr_operation_store_set_budget_workspace(&bare, &bare_workspace));
    (void)irr_operation_store_recover(&bare);
    TEST_ASSERT_TRUE(bare.ready);
    TEST_ASSERT_FALSE(rt.watering().attachOperationStore(nullptr));
    TEST_ASSERT_FALSE(rt.watering().attachOperationStore(&bare));
    const uint32_t records = rt.operationStore().journal.count;
    TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 5000,
                                            60000000, 30000000, 0));
    TEST_ASSERT_EQUAL_UINT32(records + 2u, rt.operationStore().journal.count); /* ADMIT + owner event on the checked store */
    TEST_ASSERT_FALSE(rt.configureStorageIdentity(wrong));
}

static void test_storage_loss_or_foreign_identity_cannot_become_fresh_ready_state(void)
{
    for (unsigned foreign = 0; foreign < 2u; ++foreign) {
        interrupted_recovery_fixture();
        {
            CcuRuntime old;
            TEST_ASSERT_TRUE(configure_fixture_store(old, &g_op_media, 0u, OP_REGION, 3000));
            TEST_ASSERT_TRUE(old.recoveryRequired());
        }
        /* Isolated external-loss/substitution fixture, never startup provisioning. */
        std::memset(g_op_backing, 0xFF, sizeof(g_op_backing));
        if (foreign) {
            irr_operation_store_identity_t other = g_storage_identity;
            other.bytes[0] ^= 0x40u;
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
                irr_operation_store_provision_empty(&g_op_media, 0u, OP_REGION, &other));
        }
        uint8_t before[OP_REGION];
        std::memcpy(before, g_op_backing, sizeof(before));
        CcuRuntime restarted;
        TEST_ASSERT_TRUE(restarted.configureStorageIdentity(g_storage_identity));
        TEST_ASSERT_FALSE(restarted.configureOperationStore(&g_op_media, 0u, OP_REGION, 0));
        TEST_ASSERT_FALSE(restarted.operationStoreReady());
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_IDENTITY, restarted.operationStore().status);
        TEST_ASSERT_FALSE(restarted.bootReady(0));
        TEST_ASSERT_TRUE(restarted.recoveryRequired());
        TEST_ASSERT_EQUAL_MEMORY(before, g_op_backing, sizeof(before));
    }
}

static void test_c_identity_bounds_and_idle_invalid_time_reconfiguration(void)
{
    configure_bridge_runtime();
    TEST_ASSERT_TRUE(irr_ccu_runtime_operation_store_ready());
    TEST_ASSERT_FALSE(irr_ccu_runtime_configure_storage_identity(nullptr, 16u));
    uint8_t short_identity = 1u;
    TEST_ASSERT_FALSE(irr_ccu_runtime_configure_storage_identity(&short_identity, SIZE_MAX));
    TEST_ASSERT_FALSE(irr_ccu_runtime_configure_storage_identity(&short_identity, 1u));
    uint8_t empty[16] = {0};
    TEST_ASSERT_FALSE(irr_ccu_runtime_configure_storage_identity(empty, sizeof(empty)));
    irr_operation_store_identity_t wrong = g_storage_identity;
    wrong.bytes[0] ^= 0x80u;
    TEST_ASSERT_FALSE(irr_ccu_runtime_configure_storage_identity(wrong.bytes, sizeof(wrong.bytes)));
    TEST_ASSERT_TRUE(irr_ccu_runtime_operation_store_ready()); /* bad key did not replace authority */
    TEST_ASSERT_FALSE(irr_ccu_runtime_configure_operation_store(&g_op_media, 0u, OP_REGION, UINT64_MAX));
    TEST_ASSERT_FALSE(irr_ccu_runtime_operation_store_ready());
    TEST_ASSERT_TRUE(irr_ccu_runtime_recovery_required());
    TEST_ASSERT_TRUE(irr_ccu_runtime_configure_operation_store(&g_op_media, 0u, OP_REGION, 0));
    TEST_ASSERT_TRUE(irr_ccu_runtime_control_suspended());
    TEST_ASSERT_FALSE(irr_ccu_runtime_begin_control_run(0));
    /* A separate fresh synthetic asset is needed for the busy-case contract;
     * repairing/re-verifying the old run must not restore its authority. */
    configure_bridge_runtime();
    CcuRuntime &rt = bridge_runtime();
    (void)start_delivery(rt);
    TEST_ASSERT_FALSE(irr_ccu_runtime_configure_operation_store(&g_op_media, 0u, OP_REGION, UINT64_MAX));
    TEST_ASSERT_TRUE(irr_ccu_runtime_operation_store_ready()); /* busy work was not detached */
    rt.abortAll(3000);
    complete_abort(rt, 3000);
}

static void test_unclean_completed_run_does_not_restore_admission(void)
{
    {
        CcuRuntime first;
        configure_synthetic_flow(first);
        configure_operation_store(first);
        commission_runtime(first);
        (void)start_delivery(first);
        WateringCoordinator::Feedback fb;
        fb.pc_dose_complete = true;
        fb.pc_dose_ul = 5000;
        fb.pc_dose_validity = IRR_VALIDITY_VALID;
        (void)first.step(3000, fb, nullptr, nullptr);
        fb.pc_terminal = true;
        (void)first.step(4000, fb, nullptr, nullptr);
        fb.vc_closed_ack = true;
        synthetic_quiet_sample(fb, 4500, 50);
        (void)first.step(4500, fb, nullptr, nullptr);
        synthetic_quiet_sample(fb, 5000, 50);
        (void)first.step(5000, fb, nullptr, nullptr);
        (void)first.step(6000, fb, nullptr, nullptr);
        TEST_ASSERT_FALSE(first.recoveryRequired());
        TEST_ASSERT_TRUE(first.bootReady(6000));
    }
    CcuRuntime restarted;
    TEST_ASSERT_TRUE(configure_fixture_store(restarted, &g_op_media, 0u, OP_REGION, 0));
    commission_runtime(restarted);
    for (uint32_t check = 1; check <= 3; ++check) restarted.recordBootCheck(check, true, 0);
    TEST_ASSERT_TRUE(restarted.operationStoreReady());
    TEST_ASSERT_FALSE(restarted.recoveryRequired()); /* known physical outcome is retained */
    TEST_ASSERT_FALSE(restarted.bootReady(0)); /* RAM-only enable/policy state was lost */
    TEST_ASSERT_FALSE(restarted.loop().manualDeliver(0, 1, 2, 0, 5000,
                                                    60000000, 30000000, 0));
}

static void test_abort_all_without_active_work_revokes_future_admission(void)
{
    CcuRuntime rt;
    configure_operation_store(rt);
    commission_runtime(rt);
    g_op_media.fault.fail_sync = true;
    rt.abortAll(0);
    TEST_ASSERT_FALSE(rt.loop().manualDeliver(0, 1, 2, 0, 5000,
                                             60000000, 30000000, 0));
    TEST_ASSERT_FALSE(rt.bootReady(0));
    irr_fault_reset(&g_op_media.fault);
    CcuRuntime restarted;
    TEST_ASSERT_TRUE(configure_fixture_store(restarted, &g_op_media, 0u, OP_REGION, 0));
    commission_runtime(restarted);
    for (uint32_t check = 1; check <= 3; ++check) restarted.recordBootCheck(check, true, 0);
    TEST_ASSERT_FALSE(restarted.bootReady(0));
}

static void test_run_guard_requires_explicit_intent_and_cannot_be_passed_by_ack(void)
{
    reset_operation_media();
    CcuRuntime rt;
    TEST_ASSERT_TRUE(rt.configureStorageIdentity(g_storage_identity));
    TEST_ASSERT_TRUE(rt.configureBudgetProfile(irr_test_budget_profile(), true));
    TEST_ASSERT_TRUE(rt.configureOperationStore(&g_op_media, 0u, OP_REGION, 0));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        rt.reconcileBudgetInventory(IRR_TEST_BUDGET_INVENTORY_UL, 0, true));
    commission_runtime(rt);
    for (uint32_t check = 1; check <= 3; ++check) rt.recordBootCheck(check, true, 0);
    rt.recordBootCheck(IRR_CCU_BOOT_CHECK_RUN_GUARD, true, 0);
    TEST_ASSERT_FALSE(rt.bootReady(0));
    TEST_ASSERT_TRUE(rt.controlSuspended());
    TEST_ASSERT_FALSE(rt.recoveryRequired());
    const uint32_t records = rt.operationStore().journal.count;
    TEST_ASSERT_TRUE(rt.beginControlRun(0));
    TEST_ASSERT_TRUE(rt.bootReady(0));
    TEST_ASSERT_TRUE(rt.beginControlRun(0)); /* current claim is idempotent */
    TEST_ASSERT_EQUAL_UINT32(records + 1u, rt.operationStore().journal.count);
    rt.watering().abortAll(0); /* direct component entry must also revoke */
    TEST_ASSERT_TRUE(rt.controlSuspended());
    TEST_ASSERT_FALSE(rt.beginControlRun(0));
    TEST_ASSERT_TRUE(rt.configureOperationStore(&g_op_media, 0u, OP_REGION, 1000));
    TEST_ASSERT_FALSE(rt.beginControlRun(1000));
    TEST_ASSERT_FALSE(rt.bootReady(1000));
}

static void test_guard_reverification_never_adopts_mutable_media_or_geometry(void)
{
    for (unsigned change = 0; change < 4u; ++change) {
        reset_operation_media();
        CcuRuntime rt;
        TEST_ASSERT_TRUE(configure_fixture_store(rt, &g_op_media, 0u, OP_REGION / 2u, 0));
        TEST_ASSERT_FALSE(rt.controlSuspended());
        uint8_t replacement[OP_REGION];
        irr_media_t original = g_op_media;
        const irr_media_ops_t relay{
            [](void *c, uint32_t o, uint8_t *p, uint32_t n) {
                return irr_media_read(static_cast<irr_media_t *>(c), o, p, n);
            },
            [](void *c, uint32_t o, const uint8_t *p, uint32_t n) {
                return irr_media_write(static_cast<irr_media_t *>(c), o, p, n);
            },
            [](void *c, uint32_t o, uint32_t n) {
                return irr_media_erase(static_cast<irr_media_t *>(c), o, n);
            },
            [](void *c) { return irr_media_sync(static_cast<irr_media_t *>(c)); }
        };
        if (change == 1u) {
            std::memcpy(replacement, g_op_backing, sizeof(replacement));
            irr_media_init(&g_op_media, IRR_MEDIA_FRAM, replacement, sizeof(replacement), 1u);
        } else if (change == 2u) {
            irr_media_init(&g_op_media, IRR_MEDIA_FRAM, g_op_backing, OP_REGION - 1u, 1u);
        } else if (change == 3u) {
            TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_init_backend(&g_op_media,
                IRR_MEDIA_FRAM, &relay, &original, OP_REGION, 1u));
        }
        /* Even unchanged media cannot prove ownership continuity after the
         * re-verification boundary; changed backing/context/size must not help. */
        TEST_ASSERT_TRUE(rt.configureOperationStore(&g_op_media, 0u, OP_REGION / 2u, 1000));
        TEST_ASSERT_TRUE(rt.operationStoreReady());
        TEST_ASSERT_TRUE(rt.controlSuspended());
        TEST_ASSERT_FALSE(rt.beginControlRun(1000));
    }
}

static void test_failed_guard_or_reverification_cannot_restore_authority(void)
{
    for (unsigned failure = 0; failure < 3u; ++failure) {
        reset_operation_media();
        CcuRuntime rt;
        TEST_ASSERT_TRUE(rt.configureStorageIdentity(g_storage_identity));
        TEST_ASSERT_TRUE(rt.configureBudgetProfile(irr_test_budget_profile(), true));
        TEST_ASSERT_TRUE(rt.configureOperationStore(&g_op_media, 0u, OP_REGION, 0));
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            rt.reconcileBudgetInventory(IRR_TEST_BUDGET_INVENTORY_UL, 0, true));
        if (failure == 0u) {
            g_op_media.fault.fail_sync = true; /* ambiguous guard append, not recovery */
            TEST_ASSERT_FALSE(rt.beginControlRun(0));
        } else {
            TEST_ASSERT_TRUE(rt.beginControlRun(0));
            if (failure == 1u) g_op_media.fault.fail_read_off = 0u;
            else g_op_media.fault.fail_sync = true;
            TEST_ASSERT_FALSE(rt.configureOperationStore(&g_op_media, 0u, OP_REGION, 1000));
        }
        TEST_ASSERT_TRUE(rt.controlSuspended());
        irr_fault_reset(&g_op_media.fault);
        TEST_ASSERT_TRUE(rt.configureOperationStore(&g_op_media, 0u, OP_REGION, 2000));
        TEST_ASSERT_TRUE(rt.operationStoreReady());
        TEST_ASSERT_TRUE(rt.controlSuspended());
        TEST_ASSERT_FALSE(rt.beginControlRun(2000));
    }
}

static void test_c_run_guard_ports_cannot_resume_after_abort_or_cold_recovery(void)
{
    configure_bridge_runtime();
    TEST_ASSERT_FALSE(irr_ccu_runtime_control_suspended());
    TEST_ASSERT_FALSE(irr_ccu_runtime_begin_control_run(UINT64_MAX));
    TEST_ASSERT_FALSE(irr_ccu_runtime_control_suspended());
    irr_ccu_runtime_abort_all(0);
    TEST_ASSERT_TRUE(irr_ccu_runtime_control_suspended());
    TEST_ASSERT_FALSE(irr_ccu_runtime_begin_control_run(0));
    TEST_ASSERT_TRUE(irr_ccu_runtime_operation_store_ready());
    TEST_ASSERT_FALSE(irr_ccu_runtime_recovery_required());
    CcuRuntime &rt = bridge_runtime();
    rt.~CcuRuntime();
    new (&rt) CcuRuntime();
    TEST_ASSERT_TRUE(irr_ccu_runtime_configure_storage_identity(g_storage_identity.bytes,
                                                                sizeof(g_storage_identity.bytes)));
    TEST_ASSERT_TRUE(rt.configureBudgetProfile(irr_test_budget_profile(), false));
    TEST_ASSERT_TRUE(irr_ccu_runtime_configure_operation_store(&g_op_media, 0u, OP_REGION, 0));
    for (uint32_t check = 1; check <= 3; ++check) irr_ccu_runtime_record_boot(check, true, 0);
    irr_ccu_runtime_record_boot(IRR_CCU_BOOT_CHECK_RUN_GUARD, true, 0);
    TEST_ASSERT_TRUE(irr_ccu_runtime_control_suspended());
    TEST_ASSERT_FALSE(irr_ccu_runtime_begin_control_run(0));
    TEST_ASSERT_FALSE(irr_ccu_runtime_boot_ready(0));
}

static void test_initial_reset_report_does_not_forbid_a_fresh_explicit_claim(void)
{
    CcuRuntime rt;
    rt.noteReset(1u, IRR_CLOCK_RST_WATCHDOG); /* platform boot report, no prior claim */
    configure_operation_store(rt);
    commission_runtime(rt);
    for (uint32_t check = 1; check <= 3; ++check) rt.recordBootCheck(check, true, 0);
    TEST_ASSERT_FALSE(rt.controlSuspended());
    TEST_ASSERT_TRUE(rt.bootReady(0));
    rt.noteReset(2u, IRR_CLOCK_RST_WATCHDOG); /* now a claim did exist */
    TEST_ASSERT_TRUE(rt.controlSuspended());
    TEST_ASSERT_FALSE(rt.beginControlRun(0));
}

static void test_direct_preclaim_abort_cannot_be_forgotten_by_configuration(void)
{
    reset_operation_media();
    CcuRuntime rt;
    TEST_ASSERT_TRUE(rt.configureStorageIdentity(g_storage_identity));
    TEST_ASSERT_TRUE(rt.configureBudgetProfile(irr_test_budget_profile(), true));
    TEST_ASSERT_TRUE(rt.configureOperationStore(&g_op_media, 0u, OP_REGION, 0));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        rt.reconcileBudgetInventory(IRR_TEST_BUDGET_INVENTORY_UL, 0, true));
    rt.watering().abortAll(0);
    TEST_ASSERT_TRUE(rt.controlSuspended());
    TEST_ASSERT_TRUE(rt.configureOperationStore(&g_op_media, 0u, OP_REGION, 1000));
    TEST_ASSERT_FALSE(rt.beginControlRun(1000));
    TEST_ASSERT_TRUE(rt.controlSuspended());
}

static uint8_t g_clock_bytes[2048];
static irr_media_t g_clock_media;

static void reset_clock_media(void)
{
    memset(g_clock_bytes, 0xff, sizeof(g_clock_bytes));
    irr_media_init(&g_clock_media, IRR_MEDIA_FRAM, g_clock_bytes,
                   sizeof(g_clock_bytes), 1);
}

static void test_clock_checkpoint_restores_context_not_running_time(void)
{
    reset_clock_media();
    uint64_t generation;
    {
        CcuRuntime first;
        TEST_ASSERT_TRUE(first.configureClockStore(&g_clock_media, 0, sizeof(g_clock_bytes)));
        TEST_ASSERT_TRUE(first.clockStoreReady());
        first.noteReset(7, IRR_CLOCK_RST_WATCHDOG);
        TEST_ASSERT_TRUE(first.configureClock(10000000, 1000000, 120));
        irr_calendar_t utc = runtime_utc_fixture();
        TEST_ASSERT_TRUE(first.syncClock(IRR_CLOCK_SRC_RTC, utc, 1000000, 10, 5));
        generation = first.clock().generation;
    }
    CcuRuntime recovered;
    TEST_ASSERT_TRUE(recovered.configureClockStore(&g_clock_media, 0, sizeof(g_clock_bytes)));
    TEST_ASSERT_EQUAL_UINT32(7, recovered.clock().boot_id);
    TEST_ASSERT_EQUAL_UINT32(1, recovered.clock().restart_count);
    TEST_ASSERT_EQUAL(IRR_CLOCK_RST_WATCHDOG, recovered.clock().reset_reason);
    TEST_ASSERT_EQUAL_INT16(120, recovered.clock().fixed_offset_min);
    TEST_ASSERT_EQUAL_UINT64(generation, recovered.clock().generation);
    TEST_ASSERT_FALSE(irr_clock_valid(&recovered.clock(), 1000000));
    irr_clock_snapshot_t snapshot;
    TEST_ASSERT_TRUE(recovered.clockSnapshot(0, snapshot));
    TEST_ASSERT_FALSE(snapshot.utc.valid);
    TEST_ASSERT_EQUAL_UINT16(0, snapshot.utc.year);
    recovered.noteReset(8, IRR_CLOCK_RST_POWER_ON);
    TEST_ASSERT_EQUAL_UINT32(2, recovered.clock().restart_count);
    TEST_ASSERT_EQUAL_UINT64(generation + 1, recovered.clock().generation);
    irr_calendar_t utc = runtime_utc_fixture();
    TEST_ASSERT_TRUE(recovered.syncClock(IRR_CLOCK_SRC_RTC, utc, 0, 10, 5));
    TEST_ASSERT_TRUE(recovered.clockSnapshot(0, snapshot));
    TEST_ASSERT_TRUE(snapshot.valid);
    CcuRuntime third;
    TEST_ASSERT_TRUE(third.configureClockStore(&g_clock_media, 0, sizeof(g_clock_bytes)));
    TEST_ASSERT_EQUAL_UINT32(2, third.clock().restart_count);
    TEST_ASSERT_FALSE(irr_clock_valid(&third.clock(), 0));
}

static void test_civil_corrections_do_not_extend_delivery_deadlines(void)
{
    CcuRuntime rt;
    setup_scheduled_runtime(rt);
    TEST_ASSERT_TRUE(rt.configureClock(3600000000LL, 1000000, 120));
    irr_calendar_t utc = runtime_utc_fixture();
    TEST_ASSERT_TRUE(rt.syncClock(IRR_CLOCK_SRC_RTC, utc, 0, 0, 0));
    WateringCoordinator::Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)rt.step(0, fb, nullptr, nullptr).kind);
    const irr_time_us deadline = rt.watering().current().deadline;
    const irr_time_us permit = rt.watering().current().pc_permit_us;
    const irr_operation_id_t id = rt.watering().current().operation_id;
    uint64_t generation = rt.clock().generation;
    /* Keep both corrections inside the occurrence window. A correction outside
     * it deliberately cancels pre-start work rather than starting the pump. */
    utc.minute = 15;
    TEST_ASSERT_TRUE(rt.syncClock(IRR_CLOCK_SRC_NTP, utc, 1000, 0, 0));
    fb.vc_open_ack = true;
    (void)rt.step(1000, fb, nullptr, nullptr);
    utc.minute = 5;
    TEST_ASSERT_TRUE(rt.syncClock(IRR_CLOCK_SRC_MANUAL, utc, 2000, 0, 0));
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart, (int)rt.step(2000, fb, nullptr, nullptr).kind);
    TEST_ASSERT_EQUAL_UINT64(generation + 2u, rt.clock().generation);
    TEST_ASSERT_EQUAL_INT64(deadline, rt.watering().current().deadline);
    TEST_ASSERT_EQUAL_INT64(permit, rt.watering().current().pc_permit_us);
    TEST_ASSERT_EQUAL_UINT64(id, rt.watering().current().operation_id);
    TEST_ASSERT_EQUAL_UINT32(1, rt.loop().schedulesClaimed());
    rt.abortAll(3000);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop, (int)rt.step(3000, fb, nullptr, nullptr).kind);
}

static void test_clock_checkpoint_failure_fences_calendar_not_stop(void)
{
    reset_clock_media();
    CcuRuntime rt;
    TEST_ASSERT_TRUE(rt.configureClockStore(&g_clock_media, 0, sizeof(g_clock_bytes)));
    setup_scheduled_runtime(rt);
    TEST_ASSERT_TRUE(rt.configureClock(10000000, 1000000, 120));
    irr_calendar_t utc = runtime_utc_fixture();
    TEST_ASSERT_TRUE(rt.syncClock(IRR_CLOCK_SRC_RTC, utc, 0, 10, 0));
    WateringCoordinator::Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)rt.step(0, fb, nullptr, nullptr).kind);
    fb.vc_open_ack = true;
    (void)rt.step(1000, fb, nullptr, nullptr);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart, (int)rt.step(2000, fb, nullptr, nullptr).kind);
    irr_clock_authority_t before = rt.clock();
    g_clock_media.fault.fail_sync = true;
    utc.hour = 5;
    TEST_ASSERT_FALSE(rt.syncClock(IRR_CLOCK_SRC_NTP, utc, 3000, 0, 0));
    TEST_ASSERT_EQUAL_MEMORY(&before, &rt.clock(), sizeof(before));
    TEST_ASSERT_FALSE(rt.clockStoreReady());
    irr_clock_snapshot_t snapshot;
    TEST_ASSERT_TRUE(rt.clockSnapshot(3000, snapshot));
    TEST_ASSERT_FALSE(snapshot.valid);
    TEST_ASSERT_FALSE(snapshot.utc.valid);
    TEST_ASSERT_FALSE(rt.syncClock(IRR_CLOCK_SRC_NTP, utc, 3001, 0, 0));
    rt.abortAll(3000);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop, (int)rt.step(3000, fb, nullptr, nullptr).kind);
}

static void test_failed_reset_checkpoint_still_invalidates_time(void)
{
    reset_clock_media();
    CcuRuntime rt;
    TEST_ASSERT_TRUE(rt.configureClockStore(&g_clock_media, 0, sizeof(g_clock_bytes)));
    TEST_ASSERT_TRUE(rt.configureClock(10000000, 1000000, 0));
    irr_calendar_t utc = runtime_utc_fixture();
    TEST_ASSERT_TRUE(rt.syncClock(IRR_CLOCK_SRC_RTC, utc, 5000, 0, 0));
    g_clock_media.fault.fail_sync = true;
    rt.noteReset(9, IRR_CLOCK_RST_BROWNOUT);
    TEST_ASSERT_FALSE(irr_clock_valid(&rt.clock(), 0));
    TEST_ASSERT_FALSE(rt.clockStoreReady());
    TEST_ASSERT_EQUAL_UINT32(9, rt.clock().boot_id);
    TEST_ASSERT_EQUAL_UINT32(1, rt.clock().restart_count);
}

static void test_clock_checkpoint_full_and_late_attachment_fail_safely(void)
{
    reset_clock_media();
    CcuRuntime rt;
    /* Two 91-byte records, fixture capacity rather than product layout. */
    TEST_ASSERT_TRUE(rt.configureClockStore(&g_clock_media, 0, 2u * IRR_CLOCK_STORE_RECORD_SIZE));
    TEST_ASSERT_TRUE(rt.configureClock(10000000, 1000000, 0));
    irr_calendar_t utc = runtime_utc_fixture();
    TEST_ASSERT_TRUE(rt.syncClock(IRR_CLOCK_SRC_RTC, utc, 0, 0, 0));
    TEST_ASSERT_FALSE(rt.syncClock(IRR_CLOCK_SRC_NTP, utc, 1, 0, 0));
    TEST_ASSERT_FALSE(rt.clockStoreReady());
    irr_clock_snapshot_t snapshot;
    TEST_ASSERT_TRUE(rt.clockSnapshot(1, snapshot));
    TEST_ASSERT_FALSE(snapshot.valid);
    TEST_ASSERT_FALSE(rt.configureClockStore(&g_clock_media, 0, sizeof(g_clock_bytes)));

    CcuRuntime volatile_rt;
    TEST_ASSERT_TRUE(volatile_rt.configureClock(10000000, 1000000, 0));
    irr_clock_authority_t before = volatile_rt.clock();
    TEST_ASSERT_FALSE(volatile_rt.configureClockStore(&g_clock_media, 0, sizeof(g_clock_bytes)));
    TEST_ASSERT_EQUAL_MEMORY(&before, &volatile_rt.clock(), sizeof(before));
}

static void test_clock_and_operation_regions_cannot_overlap(void)
{
    reset_clock_media();
    CcuRuntime rt;
    TEST_ASSERT_TRUE(rt.configureClockStore(&g_clock_media, 0, sizeof(g_clock_bytes)));
    TEST_ASSERT_TRUE(rt.configureStorageIdentity(g_storage_identity));
    TEST_ASSERT_FALSE(rt.configureOperationStore(&g_clock_media, 0, 1000, 0));
    TEST_ASSERT_TRUE(rt.clockStoreReady());
    for (uint8_t byte : g_clock_bytes) TEST_ASSERT_EQUAL_HEX8(0xff, byte);

    CcuRuntime other;
    configure_operation_store(other);
    TEST_ASSERT_FALSE(other.configureClockStore(&g_op_media, 0, 1000));
    TEST_ASSERT_FALSE(other.clockStoreReady());
    TEST_ASSERT_FALSE(other.configureClock(10000000, 1000000, 0));
}

static void test_c_clock_ports_publish_checked_evidence(void)
{
    configure_bridge_runtime();
    reset_clock_media();
    TEST_ASSERT_TRUE(irr_ccu_runtime_configure_clock_store(&g_clock_media, 0, sizeof(g_clock_bytes)));
    TEST_ASSERT_TRUE(irr_ccu_runtime_clock_store_ready());
    TEST_ASSERT_TRUE(irr_ccu_runtime_configure_clock(10000000, 1000000, 0));
    irr_ccu_runtime_note_reset(15, 999);
    irr_clock_snapshot_t snapshot;
    TEST_ASSERT_TRUE(irr_ccu_runtime_clock_snapshot(0, &snapshot));
    TEST_ASSERT_EQUAL_UINT32(15, snapshot.boot_id);
    TEST_ASSERT_EQUAL(IRR_CLOCK_RST_UNKNOWN, snapshot.reset_reason);
    TEST_ASSERT_FALSE(snapshot.valid);
    irr_calendar_t utc = runtime_utc_fixture();
    TEST_ASSERT_FALSE(irr_ccu_runtime_sync_clock(999, &utc, 0, 0, 0));
    TEST_ASSERT_TRUE(irr_ccu_runtime_sync_clock(IRR_CLOCK_SRC_RTC, &utc, 0, 0, 0));
    TEST_ASSERT_TRUE(irr_ccu_runtime_clock_snapshot(0, &snapshot));
    TEST_ASSERT_TRUE(snapshot.valid);
    irr_clock_snapshot_t before = snapshot;
    TEST_ASSERT_FALSE(irr_ccu_runtime_clock_snapshot(UINT64_MAX, &snapshot));
    TEST_ASSERT_FALSE(irr_ccu_runtime_clock_snapshot((uint64_t)IRR_TIME_NEVER, &snapshot));
    TEST_ASSERT_FALSE(irr_ccu_runtime_clock_snapshot(0, nullptr));
    TEST_ASSERT_EQUAL_MEMORY(&before, &snapshot, sizeof(snapshot));
}

static void test_overlapping_reconfiguration_revokes_prior_operation_run(void)
{
    uint8_t bytes[OP_REGION + sizeof(g_clock_bytes)];
    memset(bytes, 0xff, sizeof(bytes));
    irr_media_t media;
    irr_media_init(&media, IRR_MEDIA_FRAM, bytes, sizeof(bytes), 1);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_provision_empty(&media, 0, OP_REGION, &g_storage_identity));
    CcuRuntime rt;
    TEST_ASSERT_TRUE(configure_fixture_store(rt, &media, 0, OP_REGION, 0));
    commission_runtime(rt);
    for (uint32_t check = 1; check <= 3; ++check) rt.recordBootCheck(check, true, 0);
    TEST_ASSERT_TRUE(rt.configureClockStore(&media, OP_REGION, sizeof(g_clock_bytes)));
    TEST_ASSERT_TRUE(rt.bootReady(0));
    uint8_t before[sizeof(bytes)];
    memcpy(before, bytes, sizeof(bytes));
    TEST_ASSERT_FALSE(rt.configureOperationStore(&media, OP_REGION, sizeof(g_clock_bytes), 1));
    TEST_ASSERT_EQUAL_MEMORY(before, bytes, sizeof(bytes));
    TEST_ASSERT_TRUE(rt.operationStoreReady()); /* readable, not run authority */
    TEST_ASSERT_TRUE(rt.clockStoreReady());
    TEST_ASSERT_TRUE(rt.controlSuspended());
    TEST_ASSERT_FALSE(rt.bootReady(1));
    TEST_ASSERT_FALSE(rt.loop().manualDeliver(0, 1, 2, 0, 5000,
                                             60000000, 30000000, 1));
}

static uint8_t config_bytes[8192];
static irr_media_t config_media;
static irr_config_snapshot_t config_scratch;

/* Synthetic commissioning qualification, not product uncertainty constants. */
static bool qualified_config(void *ctx, const irr_config_zone_t *z)
{
    return (ctx == nullptr || *static_cast<bool *>(ctx)) &&
        z->plant_count >= 1 &&
        (z->network == IRR_NETWORK_TRUNK || z->network == IRR_NETWORK_PYRAMID);
}

static void config_inventory(CcuRuntime &rt, bool second = false)
{
    auto &c = rt.commissioning();
    TEST_ASSERT_TRUE(c.addDevice(1, DeviceRole::Vc, 1));
    TEST_ASSERT_TRUE(c.addDevice(2, DeviceRole::Pc, 2));
    TEST_ASSERT_TRUE(c.addDevice(3, DeviceRole::Vc, 3));
    TEST_ASSERT_TRUE(c.bindDestination(1, 0));
    TEST_ASSERT_TRUE(c.bindZone(1, 0, 2, 1, 0));
    if (second) {
        TEST_ASSERT_TRUE(c.addDevice(4, DeviceRole::Vc, 4));
        TEST_ASSERT_TRUE(c.bindDestination(4, 1));
        TEST_ASSERT_TRUE(c.bindZone(2, 1, 2, 4, 1));
    }
}

static irr_config_zone_t configured_zone(irr_config_policy_t policy = IRR_CONFIG_SCHEDULE)
{
    irr_config_zone_t z{};
    z.pc_serial = 2; z.vc_serial = 1; z.soil_serial = 1;
    z.plant_count = 4; z.network = IRR_NETWORK_TRUNK;
    z.enabled = 1;
    z.policy = policy; z.basis = IRR_CONFIG_PER_PLANT; z.dose_ul = 50000;
    z.manual_dose_ul = 50000; z.manual_basis = IRR_CONFIG_PER_PLANT; z.manual_max_runtime_us = 30000000;
    z.recurrence.kind = IRR_RECUR_DAILY;
    z.recurrence.hour = 6; z.recurrence.window_minutes = 30;
    z.max_runtime_us = 30000000; z.volume_limit_ul = 300000;
    z.moisture.dry_threshold_permille = 300;
    z.moisture.wet_threshold_permille = 600;
    z.moisture.daily_cap_ul = 1000000; z.moisture.campaign_cap_ul = 600000;
    z.moisture.max_campaign_doses = 3; z.moisture.soak_minutes = 1;
    z.moisture.max_sample_age_us = 1000000; z.moisture.sensor_warmup_us = 1000;
    return z;
}

static void attach_config(CcuRuntime &rt, uint32_t size = sizeof(config_bytes))
{
    memset(config_bytes, 0xff, sizeof(config_bytes));
    irr_media_init(&config_media, IRR_MEDIA_FRAM, config_bytes, sizeof(config_bytes), 1);
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.configureConfigurationStore(&config_media,
        0, size, config_scratch, qualified_config, nullptr, 0));
}

static void arm_config(CcuRuntime &rt)
{
    rt.commissioning().arm(1); rt.commissioning().arm(2);
    rt.supervisor().noteLink(1, true, 0); rt.supervisor().noteLink(2, true, 0);
    rt.recordBootCheck(IRR_CCU_BOOT_CHECK_IDENTITY, true, 0);
    rt.recordBootCheck(IRR_CCU_BOOT_CHECK_BUS, true, 0);
    TEST_ASSERT_TRUE(rt.configureClock(3600000000LL, 1000000, 0));
    irr_calendar_t utc{};
    utc.year = 2026; utc.month = 1; utc.day = 1; utc.hour = 6; utc.valid = true;
    TEST_ASSERT_TRUE(rt.syncClock(IRR_CLOCK_SRC_RTC, utc, 0, 0, 0));
}

static void test_owner_config_cas_noop_and_checked_dose(void)
{
    CcuRuntime rt;
    config_inventory(rt); attach_config(rt);
    auto z = configured_zone();
    uint64_t id = 99, rev = 99;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_STALE, rt.upsertZoneConfiguration(z, 1, id, rev, 0));
    TEST_ASSERT_EQUAL_UINT64(99, id);
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(z, 0, id, rev, 0));
    TEST_ASSERT_EQUAL_UINT64(1, id); TEST_ASSERT_EQUAL_UINT64(1, rev);
    TEST_ASSERT_EQUAL_UINT64(200000, rt.loop().entry(0).volume_ul);
    TEST_ASSERT_EQUAL_UINT64(300000, rt.loop().entry(0).volume_limit_ul);
    TEST_ASSERT_EQUAL_INT64(30000000, rt.loop().entry(0).deadline_us);
    TEST_ASSERT_EQUAL_INT(IRR_NETWORK_TRUNK, rt.loop().entry(0).network);
    TEST_ASSERT_FALSE(rt.commissioning().find(1)->armed);
    TEST_ASSERT_FALSE(rt.commissioning().find(2)->armed);
    rt.commissioning().arm(1); rt.commissioning().arm(2);
    z.id = id;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(z, rev, id, rev, 0));
    TEST_ASSERT_EQUAL_UINT64(1, rev);
    TEST_ASSERT_TRUE(rt.commissioning().find(1)->armed);
    z.basis = IRR_CONFIG_PER_ZONE;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(z, rev, id, rev, 0));
    TEST_ASSERT_EQUAL_UINT64(50000, rt.loop().entry(0).volume_ul);
    const auto before = rt.loop().entry(0).volume_ul;
    z.basis = IRR_CONFIG_PER_PLANT; z.dose_ul = UINT64_MAX / 4 + 1;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_INVALID, rt.upsertZoneConfiguration(z, rev, id, rev, 0));
    TEST_ASSERT_EQUAL_UINT64(before, rt.loop().entry(0).volume_ul);
    z = configured_zone(); z.id = 1; z.plant_count = 5; z.network = IRR_NETWORK_PYRAMID;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_INVALID, rt.upsertZoneConfiguration(z, rev, id, rev, 0));
    z.plant_count = 0;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_INVALID, rt.upsertZoneConfiguration(z, rev, id, rev, 0));
    z.plant_count = 1; z.network = IRR_NETWORK_TRUNK;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(z, rev, id, rev, 0));
    TEST_ASSERT_EQUAL_UINT64(50000, rt.loop().entry(0).volume_ul);
}

static void test_owner_config_runtime_request_and_busy_edit(void)
{
    CcuRuntime rt;
    configure_operation_store(rt); config_inventory(rt); attach_config(rt);
    auto z = configured_zone(); uint64_t id, rev;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(z, 0, id, rev, 0));
    z.id = id; z.dose_ul = 25000;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(z, rev, id, rev, 0));
    arm_config(rt);
    WateringCoordinator::Feedback fb;
    rt.step(10000, fb, nullptr, nullptr);
    TEST_ASSERT_EQUAL_UINT32(1, rt.loop().schedulesClaimed());
    TEST_ASSERT_EQUAL_UINT64(100000, rt.watering().current().volume_ul);
    TEST_ASSERT_EQUAL_UINT64(id, rt.watering().current().zone_id);
    TEST_ASSERT_EQUAL_UINT32(2, rt.watering().current().expected_config_revision);
    TEST_ASSERT_EQUAL_INT64(30010000, rt.watering().current().deadline);
    TEST_ASSERT_TRUE(rt.watering().current().window_close_us > 10000);
    z.dose_ul = 20000;
    /* A changed draft is valid even while a save cannot safely prepare. Reads
     * must preserve every claim/campaign/soak/arming/WAL byte during active work. */
    uint8_t runtime_before[sizeof(rt)],config_before[sizeof(config_bytes)],operations_before[sizeof(g_op_backing)];
    memcpy(runtime_before, &rt, sizeof(rt));
    memcpy(config_before, config_bytes, sizeof(config_bytes));
    memcpy(operations_before, g_op_backing, sizeof(g_op_backing));
    irr_config_validation_t validation{};
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.validateZoneConfiguration(z, rev, validation));
    TEST_ASSERT_TRUE(validation.valid); TEST_ASSERT_EQUAL_UINT64(80000, validation.effective_dose_ul);
    irr_ccu_config_explanation_t explanation{};
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.explainZoneConfiguration(id, rev, 10000, explanation));
    TEST_ASSERT_EQUAL_UINT64(rt.loop().entry(0).volume_ul, explanation.effective_dose_ul);
    TEST_ASSERT_EQUAL_UINT32(4, explanation.plant_multiplier);
    z.dose_ul = UINT64_MAX;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.validateZoneConfiguration(z, rev, validation));
    TEST_ASSERT_FALSE(validation.valid);
    TEST_ASSERT_EQUAL_MEMORY(runtime_before, &rt, sizeof(rt));
    TEST_ASSERT_EQUAL_MEMORY(config_before, config_bytes, sizeof(config_bytes));
    TEST_ASSERT_EQUAL_MEMORY(operations_before, g_op_backing, sizeof(g_op_backing));
    z.dose_ul = 20000;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_BUSY, rt.upsertZoneConfiguration(z, rev, id, rev, 10000));
    TEST_ASSERT_EQUAL_UINT64(2, rt.effectiveConfigurationRevision());
    TEST_ASSERT_TRUE(rt.commissioning().find(2)->armed);
}

static void test_owner_config_eight_plants_and_per_zone_request(void)
{
    for (int mode = 0; mode < 2; ++mode) {
        const auto basis = mode == 0 ? IRR_CONFIG_PER_PLANT : IRR_CONFIG_PER_ZONE;
        CcuRuntime rt;
        configure_operation_store(rt); config_inventory(rt); attach_config(rt);
        auto z = configured_zone(); uint64_t id, rev;
        z.plant_count = 8; z.network = IRR_NETWORK_PYRAMID;
        z.basis = basis; z.dose_ul = 25000;
        TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(z, 0, id, rev, 0));
        arm_config(rt);
        WateringCoordinator::Feedback fb;
        rt.step(10000, fb, nullptr, nullptr);
        TEST_ASSERT_EQUAL_UINT64(basis == IRR_CONFIG_PER_PLANT ? 200000 : 25000,
                                 rt.watering().current().volume_ul);
        TEST_ASSERT_EQUAL_UINT32(1, rt.loop().schedulesClaimed());
    }
}

static void test_owner_config_queued_and_recovery_edits_rejected(void)
{
    CcuRuntime rt;
    configure_operation_store(rt); config_inventory(rt); attach_config(rt);
    auto z = configured_zone(); uint64_t id, rev;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(z, 0, id, rev, 0));
    arm_config(rt);
    TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 5000, 30000000, 10000000, 0));
    TEST_ASSERT_TRUE(rt.watering().hasQueuedWork());
    z.id = id; z.dose_ul = 10000;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_BUSY, rt.upsertZoneConfiguration(z, rev, id, rev, 0));
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_BUSY, rt.deleteZoneConfiguration(id, rev, rev, 0));
    /* A no-op remains a no-op even with queued work. */
    z.dose_ul = 50000;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(z, rev, id, rev, 0));
    TEST_ASSERT_EQUAL_UINT64(1, rev);
}

static void test_owner_config_recovery_fence_and_manual_escape_limits(void)
{
    CcuRuntime rt;
    configure_operation_store(rt); config_inventory(rt); attach_config(rt);
    auto z = configured_zone(); uint64_t id, rev;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(z, 0, id, rev, 0));
    arm_config(rt);
    TEST_ASSERT_FALSE(rt.loop().addEntry(WateringEntry{}));
    TEST_ASSERT_FALSE(rt.loop().manualDeliver(0, 1, 2, 0, 300001, 30000000, 10000000, 0));
    TEST_ASSERT_FALSE(rt.loop().manualDeliver(0, 1, 2, 0, 5000, 30000001, 10000000, 0));
    TEST_ASSERT_FALSE(rt.loop().manualDeliver(0, 3, 2, 0, 5000, 30000000, 10000000, 0));
    g_op_media.fault.fail_read_off = 0;
    TEST_ASSERT_FALSE(rt.configureOperationStore(&g_op_media, 0, OP_REGION, 0));
    TEST_ASSERT_TRUE(rt.recoveryRequired());
    z.id = id; z.dose_ul = 10000;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_BUSY, rt.upsertZoneConfiguration(z, rev, id, rev, 0));
    TEST_ASSERT_EQUAL_UINT64(1, rt.effectiveConfigurationRevision());
}

static void test_owner_config_full_failure_ambiguity_and_restart(void)
{
    {
        CcuRuntime rt; config_inventory(rt); attach_config(rt, IRR_CONFIG_SERVICE_RECORD_SIZE);
        auto z = configured_zone(); uint64_t id, rev;
        TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(z, 0, id, rev, 0));
        rt.commissioning().arm(2);
        z.id = id; z.dose_ul = 40000;
        TEST_ASSERT_EQUAL_INT(IRR_CONFIG_FULL, rt.upsertZoneConfiguration(z, rev, id, rev, 0));
        TEST_ASSERT_TRUE(rt.configurationReady());
        TEST_ASSERT_TRUE(rt.commissioning().find(2)->armed);
        TEST_ASSERT_EQUAL_UINT64(200000, rt.loop().entry(0).volume_ul);
    }
    {
        CcuRuntime rt; config_inventory(rt); attach_config(rt);
        auto z = configured_zone(); uint64_t id, rev;
        TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(z, 0, id, rev, 0));
        z.id = id; z.dose_ul = 40000; config_media.fault.fail_sync = true;
        TEST_ASSERT_EQUAL_INT(IRR_CONFIG_IO, rt.upsertZoneConfiguration(z, rev, id, rev, 0));
        TEST_ASSERT_FALSE(rt.configurationReady());
        TEST_ASSERT_FALSE(rt.commissioning().find(2)->armed);
        TEST_ASSERT_EQUAL_UINT64(1, rt.effectiveConfigurationRevision());
        TEST_ASSERT_EQUAL_UINT64(200000, rt.loop().entry(0).volume_ul);
        TEST_ASSERT_TRUE(rt.configurationSnapshot(config_scratch));
        TEST_ASSERT_FALSE(config_scratch.ready);
        TEST_ASSERT_EQUAL_UINT64(1, config_scratch.revision);
        /* Re-arming retained devices cannot bypass the loop's authority fence. */
        rt.commissioning().arm(1); rt.commissioning().arm(2);
        TEST_ASSERT_FALSE(rt.loop().manualDeliver(0, 1, 2, 0, 5000, 30000000, 10000000, 0));
        TEST_ASSERT_EQUAL_INT(IRR_CONFIG_NOT_READY, rt.upsertZoneConfiguration(z, rev, id, rev, 0));
    }
    /* New owner and new adapter recover persisted bytes, including the complete
     * unacknowledged write. No retained service/entry object is reused. */
    irr_media_t reopened;
    irr_media_init(&reopened, IRR_MEDIA_FRAM, config_bytes, sizeof(config_bytes), 1);
    CcuRuntime recovered; config_inventory(recovered);
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, recovered.configureConfigurationStore(&reopened,
        0, sizeof(config_bytes), config_scratch, qualified_config, nullptr, 0));
    TEST_ASSERT_EQUAL_UINT64(2, recovered.effectiveConfigurationRevision());
    TEST_ASSERT_EQUAL_UINT64(160000, recovered.loop().entry(0).volume_ul);
    TEST_ASSERT_FALSE(recovered.commissioning().find(2)->armed);
}

static uint32_t config_journal_head()
{
    uint32_t offset = 0;
    while (offset < sizeof(config_bytes)) {
        uint8_t payload[IRR_JOURNAL_MAX_PAYLOAD], kind, length;
        uint64_t sequence;
        const uint32_t size = irr_journal_decode(config_bytes + offset,
            static_cast<uint32_t>(sizeof(config_bytes)) - offset, &sequence, &kind,
            payload, &length);
        if (size == 0u) break;
        offset += size;
    }
    return offset;
}

static void test_import_atomic_refusals_leave_configuration_and_journal_unchanged(void)
{
    {
        CcuRuntime rt;
        configure_operation_store(rt); config_inventory(rt); attach_config(rt);
        auto z = configured_zone(); uint64_t id, rev;
        TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(z, 0, id, rev, 0));
        z.id = id;
        irr_config_snapshot_t before{}; TEST_ASSERT_TRUE(rt.configurationSnapshot(before));
        uint8_t media_before[sizeof(config_bytes)];
        memcpy(media_before, config_bytes, sizeof(config_bytes));
        irr_config_zone_t stale[1] = { z }; stale[0].dose_ul = 40000;
        irr_config_zone_t duplicate[2] = { z, z }; duplicate[0].dose_ul = 40000;
        duplicate[1].dose_ul = 40000;
        irr_config_zone_t conflict[2] = { z, z };
        conflict[0].dose_ul = 40000; conflict[1].id = 7; conflict[1].dose_ul = 40000;
        uint64_t out = 4242;
        TEST_ASSERT_EQUAL_INT(IRR_CONFIG_STALE,
            rt.importZoneConfigurationAtomic(stale, 1, rev + 1, out, 0));
        TEST_ASSERT_EQUAL_INT(IRR_CONFIG_INVALID,
            rt.importZoneConfigurationAtomic(duplicate, 2, rev, out, 0));
        TEST_ASSERT_EQUAL_INT(IRR_CONFIG_INVALID,
            rt.importZoneConfigurationAtomic(conflict, 2, rev, out, 0));
        TEST_ASSERT_EQUAL_UINT64(4242, out);
        TEST_ASSERT_EQUAL_MEMORY(media_before, config_bytes, sizeof(config_bytes));
        irr_config_snapshot_t after{}; TEST_ASSERT_TRUE(rt.configurationSnapshot(after));
        TEST_ASSERT_EQUAL_MEMORY(&before, &after, sizeof(before));
        TEST_ASSERT_EQUAL_UINT64(1, rt.effectiveConfigurationRevision());
        TEST_ASSERT_EQUAL_UINT32(1, rt.loop().entryCount());
    }
    {
        /* Queued work is a preflight refusal with no journal or state change. */
        CcuRuntime rt;
        configure_operation_store(rt); config_inventory(rt); attach_config(rt);
        auto z = configured_zone(); uint64_t id, rev;
        TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(z, 0, id, rev, 0));
        arm_config(rt);
        TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 5000, 30000000, 10000000, 0));
        TEST_ASSERT_TRUE(rt.watering().hasQueuedWork());
        uint8_t media_before[sizeof(config_bytes)];
        memcpy(media_before, config_bytes, sizeof(config_bytes));
        z.id = id; z.dose_ul = 40000;
        uint64_t out = 0;
        TEST_ASSERT_EQUAL_INT(IRR_CONFIG_BUSY,
            rt.importZoneConfigurationAtomic(&z, 1, rev, out, 0));
        TEST_ASSERT_EQUAL_MEMORY(media_before, config_bytes, sizeof(config_bytes));
        TEST_ASSERT_EQUAL_UINT64(1, rt.effectiveConfigurationRevision());
        TEST_ASSERT_EQUAL_UINT32(1, rt.loop().entryCount());
    }
    {
        /* Active work is the same bounded refusal. */
        CcuRuntime rt;
        configure_operation_store(rt); config_inventory(rt); attach_config(rt);
        auto z = configured_zone(); uint64_t id, rev;
        TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(z, 0, id, rev, 0));
        arm_config(rt);
        WateringCoordinator::Feedback fb;
        rt.step(10000, fb, nullptr, nullptr);
        TEST_ASSERT_TRUE(rt.watering().active());
        uint8_t media_before[sizeof(config_bytes)];
        memcpy(media_before, config_bytes, sizeof(config_bytes));
        z.id = id; z.dose_ul = 40000;
        uint64_t out = 0;
        TEST_ASSERT_EQUAL_INT(IRR_CONFIG_BUSY,
            rt.importZoneConfigurationAtomic(&z, 1, rev, out, 0));
        TEST_ASSERT_EQUAL_MEMORY(media_before, config_bytes, sizeof(config_bytes));
        TEST_ASSERT_EQUAL_UINT64(1, rt.effectiveConfigurationRevision());
    }
}

static void test_import_atomic_crash_before_commit_keeps_preimport_generation(void)
{
    CcuRuntime rt; config_inventory(rt); attach_config(rt);
    auto z = configured_zone(); uint64_t id, rev;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(z, 0, id, rev, 0));
    z.id = id; z.dose_ul = 40000;
    const uint32_t head = config_journal_head();
    config_media.fault.fail_erase_off = head + IRR_CONFIG_SERVICE_RECORD_SIZE;
    uint64_t out = 0;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_IO,
        rt.importZoneConfigurationAtomic(&z, 1, rev, out, 0));
    TEST_ASSERT_EQUAL_UINT64(0, out);
    TEST_ASSERT_EQUAL_UINT64(1, rt.effectiveConfigurationRevision());
    TEST_ASSERT_EQUAL_UINT64(200000, rt.loop().entry(0).volume_ul);

    /* The durable COMMIT is absent, so cold recovery keeps the old generation. */
    irr_fault_reset(&config_media.fault);
    CcuRuntime cold; config_inventory(cold);
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, cold.configureConfigurationStore(&config_media,
        0, sizeof(config_bytes), config_scratch, qualified_config, nullptr, 0));
    TEST_ASSERT_EQUAL_UINT64(1, cold.effectiveConfigurationRevision());
    TEST_ASSERT_EQUAL_UINT32(1, cold.loop().entryCount());
    TEST_ASSERT_EQUAL_UINT64(200000, cold.loop().entry(0).volume_ul);
    irr_config_snapshot_t snapshot{}; TEST_ASSERT_TRUE(cold.configurationSnapshot(snapshot));
    TEST_ASSERT_EQUAL_UINT64(1, snapshot.revision);
    TEST_ASSERT_EQUAL_UINT64(50000, snapshot.zones[0].dose_ul);
}

static void test_import_atomic_commit_survives_cold_recovery(void)
{
    CcuRuntime rt; config_inventory(rt); attach_config(rt);
    auto z = configured_zone(); uint64_t id, rev;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(z, 0, id, rev, 0));
    z.id = id; z.dose_ul = 40000;
    uint64_t out = 0;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK,
        rt.importZoneConfigurationAtomic(&z, 1, rev, out, 0));
    TEST_ASSERT_EQUAL_UINT64(2, out);
    TEST_ASSERT_EQUAL_UINT64(160000, rt.loop().entry(0).volume_ul);

    CcuRuntime cold; config_inventory(cold);
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, cold.configureConfigurationStore(&config_media,
        0, sizeof(config_bytes), config_scratch, qualified_config, nullptr, 0));
    TEST_ASSERT_EQUAL_UINT64(2, cold.effectiveConfigurationRevision());
    TEST_ASSERT_EQUAL_UINT32(1, cold.loop().entryCount());
    TEST_ASSERT_EQUAL_UINT64(160000, cold.loop().entry(0).volume_ul);
    TEST_ASSERT_EQUAL_UINT32(2, cold.loop().entry(0).config_revision);
    irr_config_snapshot_t snapshot{}; TEST_ASSERT_TRUE(cold.configurationSnapshot(snapshot));
    TEST_ASSERT_EQUAL_UINT64(2, snapshot.revision);
    TEST_ASSERT_EQUAL_UINT64(40000, snapshot.zones[0].dose_ul);
}

static void test_owner_config_torn_write_and_rejected_recovery(void)
{
    CcuRuntime rt; config_inventory(rt); attach_config(rt);
    auto z = configured_zone(); uint64_t id, rev;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(z, 0, id, rev, 0));
    z.id = id; z.dose_ul = 40000; config_media.fault.tear_write_after = 10;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_IO, rt.upsertZoneConfiguration(z, rev, id, rev, 0));
    TEST_ASSERT_FALSE(rt.configurationReady());
    irr_fault_reset(&config_media.fault);
    CcuRuntime recovered; config_inventory(recovered);
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_IO, recovered.configureConfigurationStore(&config_media,
        0, sizeof(config_bytes), config_scratch, qualified_config, nullptr, 0));
    TEST_ASSERT_FALSE(recovered.configurationReady());
    TEST_ASSERT_EQUAL_UINT32(0, recovered.loop().entryCount());
    recovered.recordBootCheck(IRR_CCU_BOOT_CHECK_CONFIG, true, 0);
    TEST_ASSERT_FALSE(recovered.bootReady(0));
}

static void test_owner_config_regions_capabilities_binding_and_delete(void)
{
    CcuRuntime rt; configure_operation_store(rt); config_inventory(rt);
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_INVALID, rt.configureConfigurationStore(&g_op_media,
        0, OP_REGION, config_scratch, qualified_config, nullptr, 0));
    irr_media_t alias = g_op_media;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_INVALID, rt.configureConfigurationStore(&alias,
        0, OP_REGION, config_scratch, qualified_config, nullptr, 0));
    memset(config_bytes, 0xff, sizeof(config_bytes));
    irr_media_init(&config_media, IRR_MEDIA_FRAM, config_bytes, sizeof(config_bytes), 1);
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_INVALID, rt.configureConfigurationStore(&config_media,
        UINT32_MAX, 1000, config_scratch, qualified_config, nullptr, 0));
    bool qualified = false;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.configureConfigurationStore(&config_media,
        0, sizeof(config_bytes), config_scratch, qualified_config, &qualified, 0));
    auto z = configured_zone(); uint64_t id = 77, rev = 77;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_INVALID, rt.upsertZoneConfiguration(z, 0, id, rev, 0));
    qualified = true; z.outlet = 1;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_INVALID, rt.upsertZoneConfiguration(z, 0, id, rev, 0));
    z.outlet = 0; z.soil_serial = 99; z.policy = IRR_CONFIG_MOISTURE;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_INVALID, rt.upsertZoneConfiguration(z, 0, id, rev, 0));
    z = configured_zone(IRR_CONFIG_OFF);
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(z, 0, id, rev, 0));
    TEST_ASSERT_FALSE(rt.loop().entry(0).schedule_enabled);
    TEST_ASSERT_FALSE(rt.loop().entry(0).moisture_enabled);
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_STALE, rt.deleteZoneConfiguration(id, 0, rev, 0));
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.deleteZoneConfiguration(id, rev, rev, 0));
    TEST_ASSERT_EQUAL_UINT32(0, rt.loop().entryCount());
    TEST_ASSERT_EQUAL_UINT64(2, rev);
    TEST_ASSERT_FALSE(rt.configureClockStore(&config_media, 0, sizeof(config_bytes)));
    TEST_ASSERT_FALSE(rt.configureOperationStore(&config_media, 0, sizeof(config_bytes), 0));
}

static void bound_config_sample(void *, uint32_t serial, irr_time_us now, irr_telemetry_t *out)
{
    *out = irr_telemetry_t{};
    out->value = serial == 1 ? 100 : 800;
    out->quality = IRR_QUALITY_VALID;
    out->timestamp_us = now;
}

static void test_owner_config_moisture_uses_bound_soil_without_schedule_dose(void)
{
    CcuRuntime rt; configure_operation_store(rt); config_inventory(rt, true); attach_config(rt);
    auto z = configured_zone(IRR_CONFIG_MOISTURE); uint64_t id, rev;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(z, 0, id, rev, 0));
    auto second = z; second.vc_serial = 4; second.outlet = 1; second.soil_serial = 4;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(second, rev, id, rev, 0));
    irr_ccu_config_explanation_t evidence{};
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.explainZoneConfiguration(1, rev, 0, evidence));
    TEST_ASSERT_EQUAL_UINT(1, evidence.elapsed_status);
    arm_config(rt); rt.commissioning().arm(4); rt.supervisor().noteLink(4, true, 0);
    WateringCoordinator::Feedback fb;
    rt.step(10000, fb, bound_config_sample, nullptr);
    TEST_ASSERT_EQUAL_UINT32(0, rt.loop().dosesReleased()); /* warm-up */
    rt.step(12000, fb, bound_config_sample, nullptr);
    TEST_ASSERT_EQUAL_UINT32(1, rt.loop().dosesReleased());
    TEST_ASSERT_EQUAL_UINT32(0, rt.loop().schedulesClaimed());
    TEST_ASSERT_EQUAL_UINT64(200000, rt.watering().current().volume_ul);
    TEST_ASSERT_EQUAL_UINT64(1, rt.watering().current().zone_id);
    TEST_ASSERT_EQUAL_INT(IRR_OP_TRIGGER_MOISTURE, rt.watering().current().trigger);
    irr_moisture_t wet;
    TEST_ASSERT_TRUE(rt.loop().moistureState(1, wet));
    TEST_ASSERT_EQUAL_UINT64(0, wet.campaign_ul);
}

static void test_owner_config_off_pyramid_and_abort_survive_edits(void)
{
    CcuRuntime rt; configure_operation_store(rt);
    TEST_ASSERT_TRUE(rt.commissioning().addDevice(2, DeviceRole::Pc, 2));
    TEST_ASSERT_TRUE(rt.commissioning().bindZone(1, 0, 2, 0, 3));
    attach_config(rt);
    auto z = configured_zone(IRR_CONFIG_OFF);
    z.vc_serial = 0; z.soil_serial = 0; z.outlet = 3; z.network = IRR_NETWORK_PYRAMID;
    uint64_t id, rev;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(z, 0, id, rev, 0));
    arm_config(rt);
    WateringCoordinator::Feedback fb;
    rt.step(10000, fb, nullptr, nullptr);
    TEST_ASSERT_FALSE(rt.watering().active());
    TEST_ASSERT_FALSE(rt.watering().hasQueuedWork());
    TEST_ASSERT_EQUAL_UINT32(0, rt.loop().schedulesClaimed());
    rt.abortAll(11000);
    z.id = id; z.plant_count = 2;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(z, rev, id, rev, 12000));
    TEST_ASSERT_TRUE(rt.controlSuspended());
    TEST_ASSERT_FALSE(rt.beginControlRun(12000));
    TEST_ASSERT_EQUAL_INT(IRR_NETWORK_PYRAMID, rt.loop().entry(0).network);
}

static void arm_without_clock(CcuRuntime &rt)
{
    rt.commissioning().arm(1); rt.commissioning().arm(2);
    rt.supervisor().noteLink(1, true, 0); rt.supervisor().noteLink(2, true, 0);
    rt.recordBootCheck(IRR_CCU_BOOT_CHECK_IDENTITY, true, 0);
    rt.recordBootCheck(IRR_CCU_BOOT_CHECK_BUS, true, 0);
    TEST_ASSERT_TRUE(rt.configureClock(3600000000LL, 1000000, 0));
}

static void test_owner_config_moisture_elapsed_cap_uses_civil_start_epoch(void)
{
    CcuRuntime rt; configure_operation_store(rt); config_inventory(rt); attach_config(rt);
    auto z = configured_zone(IRR_CONFIG_MOISTURE);
    z.moisture.campaign_max_elapsed_s = 3600; /* >= 1 min soak */
    uint64_t id, rev;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(z, 0, id, rev, 0));
    arm_config(rt);
    irr_ccu_config_explanation_t evidence{};
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.explainZoneConfiguration(id, rev, 0, evidence));
    TEST_ASSERT_EQUAL_UINT(0, evidence.elapsed_status);
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_STALE, rt.explainZoneConfiguration(id, rev + 1, 0, evidence));
    WateringCoordinator::Feedback fb;
    rt.step(10000, fb, bound_config_sample, nullptr); /* sensor warm-up */
    rt.step(12000, fb, bound_config_sample, nullptr);
    TEST_ASSERT_EQUAL_UINT32(1, rt.loop().dosesReleased());
    irr_moisture_t state{};
    TEST_ASSERT_TRUE(rt.loop().moistureState(0, state));
    TEST_ASSERT_EQUAL_UINT32(1, state.campaign_doses);
    irr_calendar_t utc{};
    utc.year = 2026; utc.month = 1; utc.day = 1; utc.hour = 6; utc.valid = true;
    TEST_ASSERT_EQUAL_INT64(irr_calendar_to_epoch(&utc), state.campaign_start_epoch_s);
    uint8_t before[sizeof(rt)]; memcpy(before, &rt, sizeof(rt));
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.explainZoneConfiguration(id, rev, 5012000, evidence));
    TEST_ASSERT_EQUAL_UINT(0, evidence.elapsed_status);
    TEST_ASSERT_EQUAL_INT64(0, evidence.elapsed_s);
    TEST_ASSERT_EQUAL_MEMORY(before, &rt, sizeof(rt));
}

static void test_owner_config_moisture_elapsed_cap_blocks_without_civil_clock(void)
{
    CcuRuntime rt; configure_operation_store(rt); config_inventory(rt); attach_config(rt);
    auto z = configured_zone(IRR_CONFIG_MOISTURE);
    z.moisture.campaign_max_elapsed_s = 3600;
    uint64_t id, rev;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(z, 0, id, rev, 0));
    arm_without_clock(rt);
    irr_ccu_config_explanation_t evidence{};
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.explainZoneConfiguration(id, rev, 0, evidence));
    TEST_ASSERT_EQUAL_UINT(0, evidence.elapsed_status);
    WateringCoordinator::Feedback fb;
    rt.step(10000, fb, bound_config_sample, nullptr);
    rt.step(12000, fb, bound_config_sample, nullptr);
    TEST_ASSERT_EQUAL_UINT32(0, rt.loop().dosesReleased());
    irr_moisture_t state{};
    TEST_ASSERT_TRUE(rt.loop().moistureState(0, state));
    TEST_ASSERT_EQUAL_UINT32(0, state.campaign_doses);
    TEST_ASSERT_EQUAL_INT64(0, state.campaign_start_epoch_s);
}

static void stale_config_sample(void *, uint32_t, irr_time_us, irr_telemetry_t *out)
{
    *out = irr_telemetry_t{}; out->value = 100;
    out->quality = IRR_QUALITY_VALID; out->timestamp_us = 0;
}

static void test_owner_config_stale_missing_soil_never_falls_back(void)
{
    CcuRuntime rt; configure_operation_store(rt); config_inventory(rt); attach_config(rt);
    auto z = configured_zone(IRR_CONFIG_MOISTURE); uint64_t id, rev;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(z, 0, id, rev, 0));
    arm_config(rt);
    WateringCoordinator::Feedback fb;
    rt.step(10000, fb, nullptr, nullptr);
    rt.step(2000000, fb, stale_config_sample, nullptr);
    rt.step(2002000, fb, stale_config_sample, nullptr);
    TEST_ASSERT_EQUAL_UINT32(0, rt.loop().schedulesClaimed());
    TEST_ASSERT_EQUAL_UINT32(0, rt.loop().dosesReleased());
    TEST_ASSERT_FALSE(rt.watering().active());
    z.id = id; z.policy = IRR_CONFIG_SCHEDULE;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_BUSY, rt.upsertZoneConfiguration(z, rev, id, rev, 2003000));
    TEST_ASSERT_EQUAL_UINT64(1, rev);
}

static void test_owner_config_advancing_time_reaches_pc_start_with_bounded_grant(void)
{
    for (int mode = 0; mode < 4; ++mode) {
        const bool line_only = (mode & 1) != 0;
        const bool moisture = (mode & 2) != 0;
        CcuRuntime rt; configure_operation_store(rt);
        if (line_only) {
            TEST_ASSERT_TRUE(rt.commissioning().addDevice(2, DeviceRole::Pc, 2));
            TEST_ASSERT_TRUE(rt.commissioning().addDevice(3, DeviceRole::Vc, 3));
            TEST_ASSERT_TRUE(rt.commissioning().bindZone(1, 0, 2, 0, 0));
        } else config_inventory(rt);
        attach_config(rt);
        auto z = configured_zone(moisture ? IRR_CONFIG_MOISTURE : IRR_CONFIG_SCHEDULE);
        uint64_t id, revision;
        if (line_only) { z.vc_serial = 0; z.network = IRR_NETWORK_PYRAMID; }
        /* Moisture is VC-only; a line-only moisture target must be rejected. */
        if (line_only && moisture) {
            TEST_ASSERT_EQUAL_INT(IRR_CONFIG_INVALID,
                rt.upsertZoneConfiguration(z, 0, id, revision, 0));
            continue;
        }
        TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK,
            rt.upsertZoneConfiguration(z, 0, id, revision, 0));
        arm_config(rt);
        WateringCoordinator::Feedback fb;
        if (moisture) rt.step(0, fb, bound_config_sample, nullptr);
        const irr_time_us admitted = 10000;
        const irr_time_us deadline = admitted + z.max_runtime_us;
        auto cmd = rt.step(admitted, fb, moisture ? bound_config_sample : nullptr, nullptr);
        if (!line_only) {
            TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)cmd.kind);
            rt.supervisor().noteLink(1, true, 20000);
            fb.vc_open_ack = true;
            cmd = rt.step(20000, fb, nullptr, nullptr);
            TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)cmd.kind);
        }
        const irr_time_us dispatched = line_only ? 20000 : 30000;
        rt.supervisor().noteLink(2, true, dispatched);
        cmd = rt.step(dispatched, fb, nullptr, nullptr);
        TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart, (int)cmd.kind);
        TEST_ASSERT_EQUAL_UINT64(200000, rt.commandRequest().volume_ul);
        TEST_ASSERT_TRUE(rt.commandRequest().volume_ul <= z.volume_limit_ul);
        TEST_ASSERT_EQUAL_INT64(deadline, rt.commandRequest().deadline);
        TEST_ASSERT_TRUE(rt.commandRequest().pc_permit_us > 0);
        TEST_ASSERT_TRUE(rt.commandRequest().pc_permit_us <= deadline - dispatched);
        TEST_ASSERT_TRUE(dispatched + rt.commandRequest().pc_permit_us <=
                         rt.commandRequest().window_close_us);
        if (!line_only) {
            TEST_ASSERT_TRUE(rt.supervisor().permitAllowed(1, rt.commandRequest().pc_permit_us,
                WateringCoordinator::kStopMarginUs + WateringCoordinator::kDriftMarginUs,
                dispatched));
        }
        TEST_ASSERT_EQUAL_UINT32(moisture ? 0 : 1, rt.loop().schedulesClaimed());
        TEST_ASSERT_EQUAL_UINT32(moisture ? 1 : 0, rt.loop().dosesReleased());
        /* The original budget remains the stop boundary, not dispatch + max. */
        rt.supervisor().noteLink(2, true, deadline);
        if (!line_only) rt.supervisor().noteLink(1, true, deadline);
        cmd = rt.step(deadline, fb, nullptr, nullptr);
        TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop, (int)cmd.kind);
    }
}

static void test_owner_config_off_to_policy_after_idle_in_same_owner(void)
{
    for (int mode = 0; mode < 2; ++mode) {
        CcuRuntime rt; configure_operation_store(rt); config_inventory(rt); attach_config(rt);
        auto z = configured_zone(IRR_CONFIG_OFF); uint64_t id, revision;
        TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK,
            rt.upsertZoneConfiguration(z, 0, id, revision, 0));
        arm_config(rt);
        WateringCoordinator::Feedback fb;
        rt.step(10000, fb, bound_config_sample, nullptr);
        rt.step(20000, fb, bound_config_sample, nullptr);
        TEST_ASSERT_FALSE(rt.watering().active());
        TEST_ASSERT_FALSE(rt.watering().hasQueuedWork());
        TEST_ASSERT_EQUAL_UINT32(0, rt.loop().schedulesClaimed());
        TEST_ASSERT_EQUAL_UINT32(0, rt.loop().dosesReleased());
        z.id = id; z.policy = mode == 0 ? IRR_CONFIG_SCHEDULE : IRR_CONFIG_MOISTURE;
        TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK,
            rt.upsertZoneConfiguration(z, revision, id, revision, 30000));
        TEST_ASSERT_EQUAL_UINT64(2, revision);
        TEST_ASSERT_FALSE(rt.commissioning().find(1)->armed);
        TEST_ASSERT_FALSE(rt.commissioning().find(2)->armed);
        TEST_ASSERT_TRUE(rt.commissioning().arm(1));
        TEST_ASSERT_TRUE(rt.commissioning().arm(2));
        rt.step(40000, fb, bound_config_sample, nullptr);
        if (mode == 0) {
            TEST_ASSERT_EQUAL_UINT32(1, rt.loop().schedulesClaimed());
            TEST_ASSERT_EQUAL_UINT32(0, rt.loop().dosesReleased());
        } else {
            TEST_ASSERT_EQUAL_UINT32(0, rt.loop().dosesReleased());
            rt.step(42000, fb, bound_config_sample, nullptr);
            TEST_ASSERT_EQUAL_UINT32(1, rt.loop().dosesReleased());
            TEST_ASSERT_EQUAL_UINT32(0, rt.loop().schedulesClaimed());
        }
    }
}

static void client_fixture(CcuRuntime &rt, irr_config_policy_t policy = IRR_CONFIG_SCHEDULE)
{
    configure_operation_store(rt); config_inventory(rt); attach_config(rt);
    auto z = configured_zone(policy); uint64_t id, rev;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(z, 0, id, rev, 0));
    arm_config(rt);
    rt.loop().setAutomaticAdmissionEnabled(false);
}

static void recover_client_fixture(CcuRuntime &rt, irr_time_us now)
{
    config_inventory(rt);
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.configureConfigurationStore(&config_media,
        0, sizeof(config_bytes), config_scratch, qualified_config, nullptr, now));
    TEST_ASSERT_TRUE(rt.configureStorageIdentity(g_storage_identity));
    TEST_ASSERT_TRUE(rt.configureBudgetProfile(irr_test_budget_profile(), false));
    TEST_ASSERT_TRUE(rt.configureOperationStore(&g_op_media, 0, OP_REGION, now));
}

static void test_typed_lookup_scans_evicted_keyed_and_unkeyed_results_and_preserves_errors(void)
{
    CcuRuntime rt; client_fixture(rt);
    for (unsigned i = 0; i < IRR_OPERATION_STORE_SLOTS + 4; ++i) {
        const irr_time_us now = 10 + i * 2;
        const irr_operation_id_t id = i + 1;
        if ((i & 1u) != 0) {
            irr_operation_key_t key{}; key.bytes[0] = static_cast<uint8_t>(i + 1);
            irr_operation_view_t admitted{}; bool duplicate = true;
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
                rt.startClientOperation(1, 1, key, now, admitted, duplicate));
            TEST_ASSERT_FALSE(duplicate); TEST_ASSERT_EQUAL_UINT64(id, admitted.id);
        } else {
            TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 5000,
                30000000, 10000000, now));
        }
        TEST_ASSERT_EQUAL_INT((int)CcuRuntime::StopOperationResult::QueuedCancelled,
            (int)rt.stopOperation(id, now + 1));
    }
    TEST_ASSERT_FALSE(rt.watering().active());
    TEST_ASSERT_FALSE(rt.watering().hasQueuedWork());
    irr_operation_store_entry_t cached{};
    TEST_ASSERT_FALSE(irr_operation_store_get(&rt.operationStore(), 1, &cached));
    TEST_ASSERT_FALSE(irr_operation_store_get(&rt.operationStore(), 2, &cached));
    irr_operation_view_t view{};
    for (irr_operation_id_t id = 1; id <= 2; ++id) {
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, rt.lookupOperation(id, view));
        TEST_ASSERT_EQUAL_UINT64(id, view.id);
        TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_CANCELLED, view.outcome);
        TEST_ASSERT_TRUE(rt.operationView(id, view));
    }
    const irr_operation_view_t unchanged = view;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_NOT_FOUND, rt.lookupOperation(1000, view));
    TEST_ASSERT_EQUAL_MEMORY(&unchanged, &view, sizeof(view));
    /* A corrupt later record must fail even when the requested old ID was found. */
    g_op_backing[rt.operationStore().journal.head - 1] ^= 1u;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_CORRUPT, rt.lookupOperation(1, view));
    TEST_ASSERT_EQUAL_MEMORY(&unchanged, &view, sizeof(view));
    TEST_ASSERT_FALSE(rt.operationView(1, view));
    TEST_ASSERT_EQUAL_MEMORY(&unchanged, &view, sizeof(view));
}

static void test_client_retry_reads_original_before_every_owner_gate(void)
{
    CcuRuntime rt; client_fixture(rt);
    irr_operation_key_t key{}; key.bytes[0] = 7;
    irr_operation_view_t view{}; bool duplicate = true;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, rt.startClientOperation(1, 1, key, 10, view, duplicate));
    TEST_ASSERT_FALSE(duplicate);
    const auto id = view.id;
    TEST_ASSERT_EQUAL_UINT64(200000, view.requested_ul);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, rt.startClientOperation(1, 1, key, 11, view, duplicate));
    TEST_ASSERT_TRUE(duplicate); TEST_ASSERT_EQUAL_UINT64(id, view.id);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_CONFLICT, rt.startClientOperation(1, 2, key, 12, view, duplicate));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_CONFLICT, rt.startClientOperation(2, 1, key, 12, view, duplicate));
    TEST_ASSERT_EQUAL_INT((int)CcuRuntime::StopOperationResult::QueuedCancelled,
        (int)rt.stopOperation(id, 13));
    rt.abortAll(14);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, rt.startClientOperation(1, 1, key, -1, view, duplicate));
    TEST_ASSERT_TRUE(duplicate); TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_CANCELLED, view.outcome);
    CcuRuntime cold; recover_client_fixture(cold, 0);
    TEST_ASSERT_TRUE(cold.controlSuspended());
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, cold.startClientOperation(1, 1, key, 0, view, duplicate));
    TEST_ASSERT_TRUE(duplicate); TEST_ASSERT_EQUAL_UINT64(id, view.id);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_CANCELLED, view.outcome);
    key.bytes[0] = 8;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_SUSPENDED, cold.startClientOperation(1, 1, key, 0, view, duplicate));
}

static void test_client_retry_after_pc_start_terminal_and_future_key(void)
{
    CcuRuntime rt; configure_synthetic_flow(rt); client_fixture(rt);
    irr_operation_key_t key{}; key.bytes[0] = 9;
    irr_operation_view_t view{}; bool duplicate;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, rt.startClientOperation(1, 1, key, 10, view, duplicate));
    const auto id = view.id;
    WateringCoordinator::Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)rt.step(20, fb, nullptr, nullptr).kind);
    fb.vc_open_ack = true; rt.step(30, fb, nullptr, nullptr);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart, (int)rt.step(40, fb, nullptr, nullptr).kind);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, rt.startClientOperation(1, 1, key, 50, view, duplicate));
    TEST_ASSERT_TRUE(duplicate); TEST_ASSERT_EQUAL_UINT64(id, view.id);
    TEST_ASSERT_FALSE(rt.watering().enqueue(rt.watering().current(), 50));
    TEST_ASSERT_EQUAL_UINT32(1, irr_operation_store_active_count(&rt.operationStore()));
    fb.pc_dose_complete = true; fb.pc_dose_ul = 200000; fb.pc_dose_validity = IRR_VALIDITY_VALID;
    rt.step(60, fb, nullptr, nullptr);
    fb.pc_terminal = true; rt.step(70, fb, nullptr, nullptr);
    fb.vc_closed_ack = true;
    synthetic_quiet_sample(fb, 75, 2000); rt.step(75, fb, nullptr, nullptr);
    synthetic_quiet_sample(fb, 80, 2000); rt.step(80, fb, nullptr, nullptr);
    rt.step(90, fb, nullptr, nullptr); rt.step(100, fb, nullptr, nullptr);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, rt.startClientOperation(1, 1, key, 110, view, duplicate));
    TEST_ASSERT_TRUE(duplicate); TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_SUCCESS, view.outcome);
    key.bytes[0] = 10;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, rt.startClientOperation(1, 1, key, 120, view, duplicate));
    TEST_ASSERT_FALSE(duplicate); TEST_ASSERT_TRUE(view.id > id);
    TEST_ASSERT_TRUE(rt.watering().hasQueuedWork());
}

static void test_policy_reservation_and_admit_failure_reopen_conservatively(void)
{
    for (unsigned stage = 0; stage < 2; ++stage) {
        CcuRuntime rt; client_fixture(rt, IRR_CONFIG_MOISTURE);
        const auto head = rt.operationStore().journal.head;
        if (stage == 0) g_op_media.fault.fail_sync = true;
        else g_op_media.fault.fail_write_off = head + IRR_JOURNAL_HEADER_SIZE +
            irr::wc::WateringLoop::kPolicyV2Bytes + IRR_JOURNAL_CRC_SIZE;
        irr_operation_key_t key{}; key.bytes[0] = 11;
        irr_operation_view_t view{}; bool duplicate;
        TEST_ASSERT_NOT_EQUAL(IRR_OPERATION_STORE_OK,
            rt.startClientOperation(1, 1, key, 1000, view, duplicate));
        TEST_ASSERT_FALSE(rt.watering().hasQueuedWork());
        WateringCoordinator::Feedback fb;
        TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)rt.step(2000, fb, nullptr, nullptr).kind);
        irr_fault_reset(&g_op_media.fault);
        CcuRuntime cold; recover_client_fixture(cold, 500);
        irr_moisture_t restored{};
        TEST_ASSERT_TRUE(cold.loop().moistureState(0, restored));
        TEST_ASSERT_EQUAL_UINT64(200000, restored.reserved_ul);
        TEST_ASSERT_EQUAL_UINT64(200000, restored.campaign_ul);
        TEST_ASSERT_EQUAL_UINT32(1, restored.campaign_doses);
        TEST_ASSERT_EQUAL_INT(IRR_MOISTURE_AWAITING_SOAK, restored.state);
        TEST_ASSERT_EQUAL_INT64(500, restored.soak_started_us);
        TEST_ASSERT_TRUE(cold.controlSuspended());
        TEST_ASSERT_FALSE(cold.beginControlRun(500));
    }
}

static void test_policy_claim_reopens_independently_of_configuration_revision(void)
{
    CcuRuntime rt; configure_synthetic_flow(rt); client_fixture(rt);
    irr_calendar_t civil{};
    civil.year = 2026; civil.month = 1; civil.day = 1; civil.hour = 6; civil.valid = true;
    const int64_t occurrence = irr_calendar_to_epoch(&civil);
    /* A scheduled claim must come from the owner's actual due evaluation. */
    rt.loop().setAutomaticAdmissionEnabled(true);
    WateringCoordinator::Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)rt.step(0, fb, nullptr, nullptr).kind);
    rt.loop().setAutomaticAdmissionEnabled(false);
    const auto operation = rt.watering().current().operation_id;
    TEST_ASSERT_NOT_EQUAL_UINT64(0, operation);
    fb.vc_open_ack = true; rt.step(10, fb, nullptr, nullptr);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart, (int)rt.step(20, fb, nullptr, nullptr).kind);
    fb.pc_dose_complete = true; fb.pc_dose_ul = 200000; fb.pc_dose_validity = IRR_VALIDITY_VALID;
    rt.step(30, fb, nullptr, nullptr);
    fb.pc_terminal = true; rt.step(40, fb, nullptr, nullptr);
    fb.vc_closed_ack = true;
    synthetic_quiet_sample(fb, 50, 2000); rt.step(50, fb, nullptr, nullptr);
    synthetic_quiet_sample(fb, 60, 2000); rt.step(60, fb, nullptr, nullptr);
    rt.step(70, fb, nullptr, nullptr); rt.step(80, fb, nullptr, nullptr);
    TEST_ASSERT_FALSE(rt.watering().active());
    auto zone = configured_zone(); zone.id = 1; zone.dose_ul = 25000;
    uint64_t id, revision;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(zone, 1, id, revision, 90));
    TEST_ASSERT_EQUAL_UINT64(2, revision);
    CcuRuntime cold; recover_client_fixture(cold, 0);
    TEST_ASSERT_EQUAL_UINT64(2, cold.effectiveConfigurationRevision());
    TEST_ASSERT_EQUAL_UINT64(100000, cold.loop().entry(0).volume_ul);
    int64_t next = 0;
    TEST_ASSERT_TRUE(cold.loop().nextScheduledOccurrence(0, occurrence, &next, nullptr));
    TEST_ASSERT_TRUE(next > occurrence);
    TEST_ASSERT_TRUE(cold.loop().nextScheduledOccurrence(0, occurrence - 3600, &next, nullptr));
    TEST_ASSERT_TRUE(next > occurrence);
    TEST_ASSERT_TRUE(cold.controlSuspended());
}

static void test_client_retry_uses_journal_after_eviction_and_volume_edit(void)
{
    CcuRuntime rt; client_fixture(rt);
    irr_operation_key_t key{};
    irr_operation_view_t view{}; bool duplicate;
    for (unsigned i = 1; i <= 12; ++i) {
        key.bytes[0] = static_cast<uint8_t>(i);
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            rt.startClientOperation(1, 1, key, i * 10, view, duplicate));
        TEST_ASSERT_FALSE(duplicate);
        TEST_ASSERT_EQUAL_INT((int)CcuRuntime::StopOperationResult::QueuedCancelled,
            (int)rt.stopOperation(view.id, i * 10 + 1));
    }
    auto zone = configured_zone(); zone.id = 1; zone.dose_ul = 25000;
    uint64_t id, revision;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(zone, 1, id, revision, 200));
    TEST_ASSERT_EQUAL_UINT64(100000, rt.loop().entry(0).volume_ul);
    key.bytes[0] = 1;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        rt.startClientOperation(1, 1, key, 201, view, duplicate));
    TEST_ASSERT_TRUE(duplicate); TEST_ASSERT_EQUAL_UINT64(1, view.id);
    TEST_ASSERT_EQUAL_UINT64(200000, view.requested_ul);
    CcuRuntime cold; recover_client_fixture(cold, 0);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        cold.startClientOperation(1, 1, key, 0, view, duplicate));
    TEST_ASSERT_TRUE(duplicate); TEST_ASSERT_EQUAL_UINT64(1, view.id);
    TEST_ASSERT_EQUAL_UINT64(200000, view.requested_ul);
}

static void test_policy_moisture_duplicate_never_debits_twice(void)
{
    CcuRuntime rt; client_fixture(rt, IRR_CONFIG_MOISTURE);
    irr_operation_key_t key{}; key.bytes[0] = 20;
    irr_operation_view_t view{}; bool duplicate;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        rt.startClientOperation(1, 1, key, 1000, view, duplicate));
    TEST_ASSERT_EQUAL_UINT64(200000, view.reserved_ul);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        rt.startClientOperation(1, 1, key, 2000, view, duplicate));
    TEST_ASSERT_TRUE(duplicate);
    irr_moisture_t state{}; TEST_ASSERT_TRUE(rt.loop().moistureState(0, state));
    TEST_ASSERT_EQUAL_UINT64(200000, state.reserved_ul);
    TEST_ASSERT_EQUAL_UINT32(1, state.campaign_doses);
    CcuRuntime cold; recover_client_fixture(cold, 500000000000LL);
    TEST_ASSERT_TRUE(cold.loop().moistureState(0, state));
    TEST_ASSERT_EQUAL_UINT64(200000, state.reserved_ul); /* unknown downtime does not age */
    TEST_ASSERT_EQUAL_UINT32(1, state.campaign_doses);
    TEST_ASSERT_EQUAL_INT64(500000000000LL, state.last_dose_us);
    TEST_ASSERT_EQUAL_INT64(500000000000LL, state.soak_started_us);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        cold.startClientOperation(1, 1, key, 500000000001LL, view, duplicate));
    TEST_ASSERT_TRUE(duplicate);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_CANCELLED, view.outcome);
}

static void test_failed_policy_barrier_does_not_suppress_active_stop(void)
{
    CcuRuntime rt; client_fixture(rt);
    irr_operation_key_t key{}; key.bytes[0] = 21;
    irr_operation_view_t view{}; bool duplicate;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        rt.startClientOperation(1, 1, key, 10, view, duplicate));
    WateringCoordinator::Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)rt.step(20, fb, nullptr, nullptr).kind);
    fb.vc_open_ack = true; rt.step(30, fb, nullptr, nullptr);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart, (int)rt.step(40, fb, nullptr, nullptr).kind);
    rt.loop().setAutomaticAdmissionEnabled(true);
    g_op_media.fault.fail_sync = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop,
        (int)rt.step(1000000, fb, nullptr, nullptr).kind);
    TEST_ASSERT_TRUE(rt.controlSuspended());
    TEST_ASSERT_FALSE(rt.loop().policyReady());
    fb.pc_terminal = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose,
        (int)rt.step(1000010, fb, nullptr, nullptr).kind);
}

static void two_zone_client_fixture(CcuRuntime &rt, bool moisture_first)
{
    configure_operation_store(rt); config_inventory(rt, true); attach_config(rt);
    uint64_t id, revision;
    auto zone = configured_zone(moisture_first ? IRR_CONFIG_MOISTURE : IRR_CONFIG_SCHEDULE);
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(zone, 0, id, revision, 0));
    zone = configured_zone(); zone.vc_serial = 4; zone.outlet = 1; zone.soil_serial = 4;
    zone.recurrence.hour = 12; /* keep unrelated automatic work outside the soak test */
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(zone, 1, id, revision, 0));
    arm_config(rt); rt.commissioning().arm(4); rt.supervisor().noteLink(4, true, 0);
    rt.loop().setAutomaticAdmissionEnabled(false);
}

static void test_client_unchanged_zone_admits_and_retries_global_revision(void)
{
    CcuRuntime rt; two_zone_client_fixture(rt, false);
    TEST_ASSERT_EQUAL_UINT64(2, rt.effectiveConfigurationRevision());
    TEST_ASSERT_EQUAL_UINT32(2, rt.loop().entry(0).config_revision);
    TEST_ASSERT_EQUAL_UINT32(2, rt.loop().entry(1).config_revision);
    irr_operation_key_t key{}; key.bytes[0] = 30;
    irr_operation_view_t view{}; bool duplicate;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        rt.startClientOperation(1, 2, key, 10, view, duplicate));
    const auto id = view.id;
    TEST_ASSERT_FALSE(duplicate);
    TEST_ASSERT_EQUAL_UINT32(2, view.effective_revision);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        rt.startClientOperation(1, 2, key, 11, view, duplicate));
    TEST_ASSERT_TRUE(duplicate); TEST_ASSERT_EQUAL_UINT64(id, view.id);
    TEST_ASSERT_EQUAL_UINT32(2, view.effective_revision);
}

static void post_soak_config_sample(void *, uint32_t, irr_time_us now, irr_telemetry_t *out)
{
    *out = irr_telemetry_t{};
    out->value = 400; /* qualified post-soak evidence, neither dry nor target reached */
    out->quality = IRR_QUALITY_VALID;
    out->timestamp_us = now;
}

static void test_moisture_queued_stop_reconciles_evicted_terminal_without_refund(void)
{
    CcuRuntime rt; two_zone_client_fixture(rt, true);
    irr_operation_key_t key{}; key.bytes[0] = 31;
    irr_operation_view_t view{}; bool duplicate;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        rt.startClientOperation(1, 2, key, 10, view, duplicate));
    const auto moisture_id = view.id;
    TEST_ASSERT_EQUAL_INT((int)CcuRuntime::StopOperationResult::QueuedCancelled,
        (int)rt.stopOperation(moisture_id, 11));
    /* Deliberately do not step the loop until the terminal leaves its RAM cache. */
    for (unsigned i = 0; i < 12; ++i) {
        key.bytes[0] = static_cast<uint8_t>(40 + i);
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            rt.startClientOperation(2, 2, key, 20 + i * 2, view, duplicate));
        TEST_ASSERT_EQUAL_INT((int)CcuRuntime::StopOperationResult::QueuedCancelled,
            (int)rt.stopOperation(view.id, 21 + i * 2));
    }
    irr_operation_store_entry_t evicted{};
    TEST_ASSERT_FALSE(irr_operation_store_get(&rt.operationStore(), moisture_id, &evicted));
    TEST_ASSERT_TRUE(rt.operationView(moisture_id, view));
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_CANCELLED, view.outcome);
    WateringCoordinator::Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)rt.step(100, fb, nullptr, nullptr).kind);
    irr_moisture_t state{}; TEST_ASSERT_TRUE(rt.loop().moistureState(0, state));
    TEST_ASSERT_EQUAL_UINT64(200000, state.reserved_ul);
    TEST_ASSERT_EQUAL_UINT64(200000, state.campaign_ul);
    key.bytes[0] = 60;
    TEST_ASSERT_NOT_EQUAL(IRR_OPERATION_STORE_OK,
        rt.startClientOperation(1, 2, key, 101, view, duplicate));
    rt.loop().setAutomaticAdmissionEnabled(true);
    rt.step(200, fb, post_soak_config_sample, nullptr);
    rt.step(61000100, fb, post_soak_config_sample, nullptr);
    rt.loop().setAutomaticAdmissionEnabled(false);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        rt.startClientOperation(1, 2, key, 61000101, view, duplicate));
    TEST_ASSERT_TRUE(rt.loop().moistureState(0, state));
    TEST_ASSERT_EQUAL_UINT64(400000, state.reserved_ul);
    TEST_ASSERT_EQUAL_UINT32(2, state.campaign_doses);
}

static void test_moisture_active_abort_reconciles_terminal_and_allows_after_soak(void)
{
    CcuRuntime rt; configure_synthetic_flow(rt); client_fixture(rt, IRR_CONFIG_MOISTURE);
    irr_operation_key_t key{}; key.bytes[0] = 61;
    irr_operation_view_t view{}; bool duplicate;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        rt.startClientOperation(1, 1, key, 10, view, duplicate));
    const auto id = view.id;
    WateringCoordinator::Feedback fb;
    rt.step(20, fb, nullptr, nullptr);
    fb.vc_open_ack = true; rt.step(30, fb, nullptr, nullptr);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart, (int)rt.step(40, fb, nullptr, nullptr).kind);
    TEST_ASSERT_EQUAL_INT((int)CcuRuntime::StopOperationResult::ActiveStopAccepted,
        (int)rt.stopOperation(id, 50));
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop, (int)rt.step(60, fb, nullptr, nullptr).kind);
    fb.pc_terminal = true;
    fb.pc_dose_validity = IRR_VALIDITY_VALID;
    fb.pc_dose_ul = 0; /* known meter outcome; the policy debit is still retained */
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose, (int)rt.step(70, fb, nullptr, nullptr).kind);
    fb.vc_closed_ack = true;
    synthetic_quiet_sample(fb, 75, 0); rt.step(75, fb, nullptr, nullptr);
    synthetic_quiet_sample(fb, 80, 0); rt.step(80, fb, nullptr, nullptr);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Idle, (int)rt.watering().phase());
    TEST_ASSERT_TRUE(rt.operationView(id, view));
    TEST_ASSERT_EQUAL_INT(IRR_OP_PHASE_TERMINAL, view.phase);
    rt.step(90, fb, nullptr, nullptr);
    key.bytes[0] = 62;
    TEST_ASSERT_NOT_EQUAL(IRR_OPERATION_STORE_OK,
        rt.startClientOperation(1, 1, key, 100, view, duplicate));
    rt.loop().setAutomaticAdmissionEnabled(true);
    rt.step(200, fb, post_soak_config_sample, nullptr);
    rt.step(61000090, fb, post_soak_config_sample, nullptr);
    rt.loop().setAutomaticAdmissionEnabled(false);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        rt.startClientOperation(1, 1, key, 61000091, view, duplicate));
    irr_moisture_t state{}; TEST_ASSERT_TRUE(rt.loop().moistureState(0, state));
    TEST_ASSERT_EQUAL_UINT64(400000, state.reserved_ul);
    TEST_ASSERT_EQUAL_UINT32(2, state.campaign_doses);
}

static void test_failed_moisture_terminal_keeps_pending_and_holds_soak(void)
{
    for (unsigned active = 0; active < 2; ++active) {
        CcuRuntime rt; client_fixture(rt, IRR_CONFIG_MOISTURE);
        irr_operation_key_t key{}; key.bytes[0] = 63;
        irr_operation_view_t view{}; bool duplicate;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            rt.startClientOperation(1, 1, key, 10, view, duplicate));
        const auto id = view.id;
        WateringCoordinator::Feedback fb;
        if (active) {
            rt.step(20, fb, nullptr, nullptr);
            fb.vc_open_ack = true; rt.step(30, fb, nullptr, nullptr);
            rt.step(40, fb, nullptr, nullptr);
            rt.stopOperation(id, 50); rt.step(60, fb, nullptr, nullptr);
            fb.pc_terminal = true; rt.step(70, fb, nullptr, nullptr);
            fb.vc_closed_ack = true;
        }
        g_op_media.fault.fail_sync = true;
        if (active) rt.step(80, fb, nullptr, nullptr);
        else TEST_ASSERT_EQUAL_INT((int)CcuRuntime::StopOperationResult::Rejected,
            (int)rt.stopOperation(id, 80));
        rt.step(100, fb, nullptr, nullptr);
        rt.step(200, fb, nullptr, nullptr);
        irr_moisture_t state{}; TEST_ASSERT_TRUE(rt.loop().moistureState(0, state));
        TEST_ASSERT_EQUAL_INT64(200, state.soak_started_us);
        TEST_ASSERT_EQUAL_INT64(200, state.last_dose_us);
        TEST_ASSERT_EQUAL_UINT64(200000, state.reserved_ul);
        TEST_ASSERT_FALSE(rt.loop().rearmMoisture(0, 200));
        TEST_ASSERT_TRUE(rt.controlSuspended());
    }
}

static void test_retained_moisture_soak_edits_rejected_before_ack_and_reopen(void)
{
    CcuRuntime rt; client_fixture(rt, IRR_CONFIG_MOISTURE);
    auto zone = configured_zone(IRR_CONFIG_MOISTURE); zone.id = 1;
    zone.moisture.soak_minutes = 60;
    uint64_t id, revision;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(zone, 1, id, revision, 1));
    arm_config(rt);
    irr_operation_key_t key{}; key.bytes[0] = 64;
    irr_operation_view_t view{}; bool duplicate;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        rt.startClientOperation(1, 2, key, 10, view, duplicate));
    rt.stopOperation(view.id, 11);
    WateringCoordinator::Feedback fb; rt.step(20, fb, nullptr, nullptr);
    const auto policy_head = rt.operationStore().journal.head;
    uint8_t original_config[sizeof(config_bytes)];
    memcpy(original_config, config_bytes, sizeof(config_bytes));
    zone.moisture.soak_minutes = 120;
    uint8_t prior_runtime[sizeof(rt)], prior_operations[sizeof(g_op_backing)];
    memcpy(prior_runtime, &rt, sizeof(rt)); memcpy(prior_operations, g_op_backing, sizeof(g_op_backing));
    irr_config_validation_t draft{};
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.validateZoneConfiguration(zone, 2, draft));
    TEST_ASSERT_TRUE(draft.valid); /* Does not promise a stateful edit can commit. */
    irr_ccu_config_explanation_t explanation{};
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.explainZoneConfiguration(1, 2, 0, explanation));
    TEST_ASSERT_EQUAL_UINT32(60, explanation.zone.moisture.soak_minutes);
    TEST_ASSERT_EQUAL_UINT32(120, draft.normalized_candidate.moisture.soak_minutes);
    TEST_ASSERT_EQUAL_MEMORY(prior_runtime, &rt, sizeof(rt));
    TEST_ASSERT_EQUAL_MEMORY(prior_operations, g_op_backing, sizeof(g_op_backing));
    TEST_ASSERT_EQUAL_MEMORY(original_config, config_bytes, sizeof(config_bytes));
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_BUSY, rt.upsertZoneConfiguration(zone, 2, id, revision, 30));
    zone.moisture.soak_minutes = 30;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_BUSY, rt.upsertZoneConfiguration(zone, 2, id, revision, 40));
    TEST_ASSERT_EQUAL_UINT64(2, rt.effectiveConfigurationRevision());
    TEST_ASSERT_EQUAL_UINT32(policy_head, rt.operationStore().journal.head);
    TEST_ASSERT_EQUAL_MEMORY(original_config, config_bytes, sizeof(config_bytes));
    irr_moisture_t state{}; TEST_ASSERT_TRUE(rt.loop().moistureState(0, state));
    TEST_ASSERT_EQUAL_INT64(3600000000LL, state.soak_duration_us);
    CcuRuntime cold; recover_client_fixture(cold, 100);
    TEST_ASSERT_EQUAL_UINT64(2, cold.effectiveConfigurationRevision());
    TEST_ASSERT_EQUAL_UINT16(60, cold.loop().entry(0).moisture.soak_minutes);
    TEST_ASSERT_TRUE(cold.loop().moistureState(0, state));
    TEST_ASSERT_EQUAL_INT64(3600000000LL, state.soak_duration_us);
    TEST_ASSERT_EQUAL_UINT64(200000, state.reserved_ul);
}

static void test_retained_moisture_cap_edits_rejected_and_sticky_evidence_reopens(void)
{
    for (unsigned sticky = 0; sticky < 2; ++sticky) {
        CcuRuntime rt; client_fixture(rt, IRR_CONFIG_MOISTURE);
        auto zone = configured_zone(IRR_CONFIG_MOISTURE); zone.id = 1;
        zone.moisture.campaign_cap_ul = sticky ? 200000 : 600000;
        uint64_t id, revision;
        TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(zone, 1, id, revision, 1));
        arm_config(rt);
        const uint64_t initial_revision = rt.effectiveConfigurationRevision();
        irr_operation_key_t key{}; key.bytes[0] = 65;
        irr_operation_view_t view{}; bool duplicate;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            rt.startClientOperation(1, initial_revision, key, 10, view, duplicate));
        rt.stopOperation(view.id, 11);
        WateringCoordinator::Feedback fb; rt.step(20, fb, nullptr, nullptr);
        uint8_t original_config[sizeof(config_bytes)];
        memcpy(original_config, config_bytes, sizeof(config_bytes));
        zone.moisture.campaign_cap_ul = sticky ? 250000 : 200000;
        TEST_ASSERT_EQUAL_INT(IRR_CONFIG_BUSY,
            rt.upsertZoneConfiguration(zone, initial_revision, id, revision, 30));
        zone.moisture.campaign_cap_ul = 800000;
        TEST_ASSERT_EQUAL_INT(IRR_CONFIG_BUSY,
            rt.upsertZoneConfiguration(zone, initial_revision, id, revision, 40));
        TEST_ASSERT_EQUAL_MEMORY(original_config, config_bytes, sizeof(config_bytes));
        irr_moisture_t state{}; TEST_ASSERT_TRUE(rt.loop().moistureState(0, state));
        TEST_ASSERT_EQUAL_INT(sticky, state.limit_pending);
        CcuRuntime cold; recover_client_fixture(cold, 100);
        TEST_ASSERT_EQUAL_UINT64(initial_revision, cold.effectiveConfigurationRevision());
        TEST_ASSERT_TRUE(cold.loop().moistureState(0, state));
        TEST_ASSERT_EQUAL_INT(sticky, state.limit_pending);
        TEST_ASSERT_EQUAL_UINT64(200000, state.campaign_ul);
        TEST_ASSERT_EQUAL_UINT64(sticky ? 200000 : 600000, state.cfg.campaign_cap_ul);
    }
}

static irr_operation_budget_profile_t small_budget_profile()
{
    auto profile = irr_test_budget_profile();
    profile.id = 0x4255444745540001ULL;
    profile.capacity_ul = 1000000;
    profile.reserve_ul = 100000;
    profile.count = 2;
    for (uint8_t i = 0; i < profile.count; ++i) profile.zones[i].rolling_cap_ul = 1000000;
    return profile;
}

static void budget_client_fixture(CcuRuntime &rt, const irr_operation_budget_profile_t &profile,
                                  uint64_t inventory, bool moisture_second, bool qualified_meter = true)
{
    reset_operation_media();
    TEST_ASSERT_TRUE(rt.configureStorageIdentity(g_storage_identity));
    TEST_ASSERT_TRUE(rt.configureBudgetProfile(profile, true));
    TEST_ASSERT_TRUE(rt.configureCommonMeter(qualified_meter)); /* explicit synthetic qualification */
    if (qualified_meter) configure_synthetic_flow(rt);
    TEST_ASSERT_TRUE(rt.configureOperationStore(&g_op_media, 0, OP_REGION, 0));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, rt.reconcileBudgetInventory(inventory, 0, true));
    TEST_ASSERT_TRUE(rt.beginControlRun(0));
    config_inventory(rt, true); attach_config(rt);
    uint64_t id, revision;
    auto zone = configured_zone();
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(zone, 0, id, revision, 0));
    zone = configured_zone(moisture_second ? IRR_CONFIG_MOISTURE : IRR_CONFIG_SCHEDULE);
    zone.vc_serial = 4; zone.outlet = 1; zone.soil_serial = 4;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(zone, 1, id, revision, 0));
    arm_config(rt); rt.commissioning().arm(4); rt.supervisor().noteLink(4, true, 0);
    rt.loop().setAutomaticAdmissionEnabled(false);
}

static void test_owner_budget_is_required_and_inventory_is_never_guessed(void)
{
    reset_operation_media();
    CcuRuntime missing;
    TEST_ASSERT_TRUE(missing.configureStorageIdentity(g_storage_identity));
    TEST_ASSERT_FALSE(missing.configureOperationStore(&g_op_media, 0, OP_REGION, 0));
    TEST_ASSERT_FALSE(missing.beginControlRun(0));
    TEST_ASSERT_FALSE(missing.budgetReady());
    CcuRuntime staged;
    TEST_ASSERT_TRUE(staged.configureStorageIdentity(g_storage_identity));
    TEST_ASSERT_TRUE(staged.configureBudgetProfile(small_budget_profile(), true));
    TEST_ASSERT_TRUE(staged.configureOperationStore(&g_op_media, 0, OP_REGION, 0));
    irr_budget_t budget{};
    TEST_ASSERT_TRUE(staged.budgetSnapshot(budget));
    TEST_ASSERT_FALSE(budget.tank_known);
    TEST_ASSERT_FALSE(staged.budgetReady());
    TEST_ASSERT_FALSE(staged.beginControlRun(0));
    TEST_ASSERT_NOT_EQUAL(IRR_OPERATION_STORE_OK, staged.reconcileBudgetInventory(500000, 0, false));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, staged.reconcileBudgetInventory(500000, 0, true));
    TEST_ASSERT_TRUE(staged.budgetReady());
    TEST_ASSERT_TRUE(staged.beginControlRun(0));
    TEST_ASSERT_NOT_EQUAL(IRR_OPERATION_STORE_OK, staged.reconcileBudgetInventory(900000, 1, true));
    TEST_ASSERT_TRUE(staged.budgetSnapshot(budget));
    TEST_ASSERT_EQUAL_UINT64(500000, budget.available_ul);
}

static void test_owner_profile_mismatch_and_unsupported_draws_never_enable(void)
{
    CcuRuntime rt; budget_client_fixture(rt, small_budget_profile(), 900000, false);
    const auto head = rt.operationStore().journal.head;
    for (int trigger = IRR_OP_TRIGGER_MAINTENANCE; trigger <= IRR_OP_TRIGGER_UPDATE; ++trigger) {
        DeliveryRequest request;
        request.destination = 0; request.zone_id = 1; request.pc_serial = 2; request.vc_serial = 1;
        request.trigger = static_cast<irr_operation_trigger_t>(trigger);
        request.volume_ul = 200000; request.deadline = 60000000;
        request.pc_permit_us = 1000000; request.expected_config_revision = 2;
        TEST_ASSERT_FALSE(rt.watering().enqueue(request, 10));
    }
    TEST_ASSERT_EQUAL_UINT32(head, rt.operationStore().journal.head);
    auto wrong = small_budget_profile(); wrong.reserve_ul = 200000;
    CcuRuntime mismatch;
    TEST_ASSERT_TRUE(mismatch.configureStorageIdentity(g_storage_identity));
    TEST_ASSERT_TRUE(mismatch.configureBudgetProfile(wrong, false));
    TEST_ASSERT_FALSE(mismatch.configureOperationStore(&g_op_media, 0, OP_REGION, 100));
    TEST_ASSERT_FALSE(mismatch.budgetReady());
    TEST_ASSERT_FALSE(mismatch.beginControlRun(100));
    TEST_ASSERT_NOT_EQUAL(IRR_OPERATION_STORE_OK, mismatch.reconcileBudgetInventory(900000, 100, true));
}

static void test_shared_preflight_refusal_never_debits_policy_or_allocates_id(void)
{
    for (unsigned cause = 0; cause < 3; ++cause) {
        auto profile = small_budget_profile();
        if (cause == 1) profile.zones[0].rolling_cap_ul = 100000;
        if (cause == 2) profile.count = 1; /* zone 2 deliberately has no qualified cap */
        CcuRuntime rt; budget_client_fixture(rt, profile, cause == 0 ? 250000 : 900000, true);
        const auto head = rt.operationStore().journal.head;
        const auto next = rt.operationStore().next_id;
        irr_operation_key_t key{}; key.bytes[0] = 80;
        irr_operation_view_t view{}; bool duplicate;
        const uint64_t zone = cause == 2 ? 2 : 1;
        TEST_ASSERT_EQUAL_INT(cause == 0 ? IRR_OPERATION_STORE_ERR_BUDGET_WATER :
            (cause == 1 ? IRR_OPERATION_STORE_ERR_BUDGET_CAP : IRR_OPERATION_STORE_ERR_BUDGET_PROFILE),
            rt.startClientOperation(zone, 2, key, 10, view, duplicate));
        TEST_ASSERT_FALSE(duplicate);
        TEST_ASSERT_EQUAL_UINT32(head, rt.operationStore().journal.head);
        TEST_ASSERT_EQUAL_UINT64(next, rt.operationStore().next_id);
        TEST_ASSERT_FALSE(rt.watering().hasQueuedWork());
        irr_moisture_t state{}; TEST_ASSERT_TRUE(rt.loop().moistureState(1, state));
        TEST_ASSERT_EQUAL_UINT64(0, state.reserved_ul);
        TEST_ASSERT_EQUAL_UINT32(0, state.campaign_doses);
    }
}

static void test_shared_budget_competing_real_triggers_and_duplicate_charge_once(void)
{
    CcuRuntime rt; budget_client_fixture(rt, small_budget_profile(), 450000, true);
    irr_operation_key_t key{}; key.bytes[0] = 81;
    irr_operation_view_t view{}; bool duplicate;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        rt.startClientOperation(1, 2, key, 10, view, duplicate));
    const auto manual = view.id;
    irr_budget_t budget{}; TEST_ASSERT_TRUE(rt.budgetSnapshot(budget));
    TEST_ASSERT_EQUAL_UINT64(200000, view.reserved_ul);
    TEST_ASSERT_EQUAL_UINT64(150000, irr_budget_spendable(&budget));
    const auto head = rt.operationStore().journal.head;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        rt.startClientOperation(1, 2, key, 11, view, duplicate));
    TEST_ASSERT_TRUE(duplicate);
    TEST_ASSERT_EQUAL_UINT32(head, rt.operationStore().journal.head);
    rt.loop().setAutomaticAdmissionEnabled(true);
    WateringCoordinator::Feedback fb;
    rt.step(20, fb, dry_fixture_sample, nullptr);
    TEST_ASSERT_EQUAL_UINT32(0, rt.loop().schedulesClaimed());
    TEST_ASSERT_EQUAL_UINT32(0, rt.loop().dosesReleased());
    irr_moisture_t moisture{}; TEST_ASSERT_TRUE(rt.loop().moistureState(1, moisture));
    TEST_ASSERT_EQUAL_UINT64(0, moisture.reserved_ul);
    TEST_ASSERT_TRUE(rt.budgetSnapshot(budget));
    TEST_ASSERT_EQUAL_UINT64(150000, irr_budget_spendable(&budget));
    /* The failed automatic attempts did not consume their occurrence or cap.
     * Cancellation after opening is not pre-dispatch and cannot refund water. */
    TEST_ASSERT_EQUAL_INT((int)CcuRuntime::StopOperationResult::ActiveStopAccepted,
        (int)rt.stopOperation(manual, 30));
    TEST_ASSERT_TRUE(rt.budgetSnapshot(budget));
    TEST_ASSERT_EQUAL_UINT64(150000, irr_budget_spendable(&budget));
}

static void test_failed_shared_terminal_keeps_reservation_and_stop_possible(void)
{
    CcuRuntime rt; budget_client_fixture(rt, small_budget_profile(), 500000, true);
    irr_operation_key_t key{}; key.bytes[0] = 82;
    irr_operation_view_t view{}; bool duplicate;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        rt.startClientOperation(2, 2, key, 10, view, duplicate));
    g_op_media.fault.fail_sync = true;
    TEST_ASSERT_EQUAL_INT((int)CcuRuntime::StopOperationResult::Rejected,
        (int)rt.stopOperation(view.id, 11));
    irr_budget_t budget{}; TEST_ASSERT_FALSE(rt.budgetSnapshot(budget));
    TEST_ASSERT_EQUAL_UINT64(200000, irr_budget_spendable(&rt.operationStore().budget->ledger));
    irr_moisture_t moisture{}; TEST_ASSERT_TRUE(rt.loop().moistureState(1, moisture));
    TEST_ASSERT_EQUAL_UINT64(200000, moisture.reserved_ul);
    TEST_ASSERT_FALSE(rt.bootReady(12));
}

static void test_shared_predispatch_cancel_refunds_only_real_shared_reservation(void)
{
    CcuRuntime rt; budget_client_fixture(rt, small_budget_profile(), 500000, true);
    irr_operation_key_t key{}; key.bytes[0] = 83;
    irr_operation_view_t view{}; bool duplicate;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        rt.startClientOperation(2, 2, key, 10, view, duplicate));
    TEST_ASSERT_EQUAL_INT((int)CcuRuntime::StopOperationResult::QueuedCancelled,
        (int)rt.stopOperation(view.id, 11));
    irr_budget_t budget{}; TEST_ASSERT_TRUE(rt.budgetSnapshot(budget));
    TEST_ASSERT_EQUAL_UINT64(400000, irr_budget_spendable(&budget));
    irr_moisture_t moisture{}; TEST_ASSERT_TRUE(rt.loop().moistureState(1, moisture));
    TEST_ASSERT_EQUAL_UINT64(200000, moisture.reserved_ul);
    TEST_ASSERT_EQUAL_UINT64(200000, moisture.campaign_ul);
}

static void finish_budget_client(CcuRuntime &rt, irr_time_us now, uint64_t measured)
{
    WateringCoordinator::Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)rt.step(now + 1, fb, nullptr, nullptr).kind);
    fb.vc_open_ack = true; rt.step(now + 2, fb, nullptr, nullptr);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart, (int)rt.step(now + 3, fb, nullptr, nullptr).kind);
    fb.pc_dose_complete = true; fb.pc_dose_validity = IRR_VALIDITY_VALID; fb.pc_dose_ul = measured;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop, (int)rt.step(now + 4, fb, nullptr, nullptr).kind);
    fb.pc_terminal = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose, (int)rt.step(now + 5, fb, nullptr, nullptr).kind);
    fb.vc_closed_ack = true;
    synthetic_quiet_sample(fb, now + 6, static_cast<uint64_t>(now) + measured);
    rt.step(now + 6, fb, nullptr, nullptr);
    synthetic_quiet_sample(fb, now + 7, static_cast<uint64_t>(now) + measured);
    rt.step(now + 7, fb, nullptr, nullptr);
    rt.step(now + 8, fb, nullptr, nullptr);
}

static void test_shared_unknown_meter_terminal_preserves_lower_bound_and_fences(void)
{
    CcuRuntime rt; budget_client_fixture(rt, small_budget_profile(), 900000, false, false);
    irr_operation_key_t key{}; key.bytes[0] = 84;
    irr_operation_view_t view{}; bool duplicate;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        rt.startClientOperation(1, 2, key, 10, view, duplicate));
    const auto id = view.id;
    finish_budget_client(rt, 10, 250000); /* numeric validity is NOT commissioning */
    TEST_ASSERT_TRUE(rt.operationView(id, view));
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_UNCERTAIN, view.outcome);
    TEST_ASSERT_EQUAL_UINT64(250000, view.common_meter_ul);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN, view.uncertain_ul);
    bool terminal_unknown = false;
    for (uint32_t i = 0u; i < rt.operationStore().event_count; ++i) {
        const irr_operation_store_event_t &event = rt.operationStore().events[i];
        if (event.event_type == IRR_OPERATION_EVENT_OPERATION_TERMINAL &&
            event.link == id) {
            terminal_unknown = !event.volume_known &&
                event.volume_ul == IRR_OPERATION_STORE_EVENT_VOLUME_UNKNOWN;
        }
    }
    TEST_ASSERT_TRUE(terminal_unknown);
    irr_budget_t budget{}; TEST_ASSERT_TRUE(rt.budgetSnapshot(budget));
    TEST_ASSERT_FALSE(budget.tank_known); TEST_ASSERT_TRUE(budget.uncertain);
    TEST_ASSERT_EQUAL_UINT64(250000, budget.lifetime_consumed_ul);
    TEST_ASSERT_FALSE(rt.budgetReady()); TEST_ASSERT_TRUE(rt.recoveryRequired());
    key.bytes[0] = 85;
    TEST_ASSERT_NOT_EQUAL(IRR_OPERATION_STORE_OK,
        rt.startClientOperation(2, 2, key, 20, view, duplicate));
    TEST_ASSERT_NOT_EQUAL(IRR_OPERATION_STORE_OK, rt.reconcileBudgetInventory(900000, 21, true));
}

static void test_shared_cap_and_interval_preflight_remains_before_policy(void)
{
    for (unsigned cap = 0; cap < 2; ++cap) {
        auto profile = small_budget_profile();
        profile.zones[0].rolling_cap_ul = cap ? 200000 : 1000000;
        profile.zones[0].minimum_interval_us = cap ? 0 : 1000000;
        CcuRuntime rt; budget_client_fixture(rt, profile, 900000, false);
        irr_operation_key_t key{}; key.bytes[0] = 86;
        irr_operation_view_t view{}; bool duplicate;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            rt.startClientOperation(1, 2, key, 10, view, duplicate));
        finish_budget_client(rt, 10, 200000);
        TEST_ASSERT_TRUE(rt.budgetReady());
        const auto head = rt.operationStore().journal.head;
        const auto next = rt.operationStore().next_id;
        key.bytes[0] = 87;
        TEST_ASSERT_EQUAL_INT(cap ? IRR_OPERATION_STORE_ERR_BUDGET_CAP : IRR_OPERATION_STORE_ERR_BUDGET_INTERVAL,
            rt.startClientOperation(1, 2, key, 100, view, duplicate));
        TEST_ASSERT_EQUAL_UINT32(head, rt.operationStore().journal.head);
        TEST_ASSERT_EQUAL_UINT64(next, rt.operationStore().next_id);
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            rt.startClientOperation(1, 2, key, cap ? 86400000017LL : 1000017, view, duplicate));
    }
}

static void test_shared_all_sixteen_slots_survive_repeated_cold_rebase_and_cache_eviction(void)
{
    CcuRuntime rt; configure_synthetic_flow(rt); client_fixture(rt);
    irr_operation_key_t key{};
    irr_operation_view_t view{}; bool duplicate;
    for (unsigned i = 0; i < IRR_BUDGET_SLOTS; ++i) {
        key.bytes[0] = static_cast<uint8_t>(90 + i);
        const irr_time_us now = static_cast<irr_time_us>(i) * 1000 + 10;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            rt.startClientOperation(1, 1, key, now, view, duplicate));
        finish_budget_client(rt, now, 200000);
    }
    irr_budget_t before{}; TEST_ASSERT_TRUE(rt.budgetSnapshot(before));
    const auto head = rt.operationStore().journal.head;
    key.bytes[0] = 110;
    TEST_ASSERT_NOT_EQUAL(IRR_OPERATION_STORE_OK,
        rt.startClientOperation(1, 1, key, 17000, view, duplicate));
    TEST_ASSERT_EQUAL_UINT32(head, rt.operationStore().journal.head);
    irr_operation_store_entry_t evicted{};
    TEST_ASSERT_FALSE(irr_operation_store_get(&rt.operationStore(), 1, &evicted));
    TEST_ASSERT_TRUE(rt.operationView(1, view));
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_SUCCESS, view.outcome);
    for (unsigned boot = 0; boot < 3; ++boot) {
        CcuRuntime cold; recover_client_fixture(cold, 100 - boot);
        irr_budget_t recovered{}; TEST_ASSERT_TRUE(cold.budgetSnapshot(recovered));
        TEST_ASSERT_EQUAL_UINT64(before.available_ul, recovered.available_ul);
        TEST_ASSERT_EQUAL_UINT64(3200000, recovered.lifetime_consumed_ul);
        unsigned retained = 0;
        for (const auto &entry : recovered.entries) {
            if (entry.id == 0) continue;
            ++retained;
            TEST_ASSERT_TRUE(entry.terminal);
            TEST_ASSERT_EQUAL_INT64(100 - boot, entry.finished_us);
        }
        TEST_ASSERT_EQUAL_UINT32(IRR_BUDGET_SLOTS, retained);
        TEST_ASSERT_TRUE(cold.controlSuspended());
        TEST_ASSERT_FALSE(cold.beginControlRun(100 - boot));
        TEST_ASSERT_NOT_EQUAL(IRR_OPERATION_STORE_OK,
            cold.reconcileBudgetInventory(IRR_TEST_BUDGET_INVENTORY_UL, 100 - boot, true));
    }
}

static void test_budget_write_failure_still_stops_real_pc_kernel(void)
{
    CcuRuntime rt; budget_client_fixture(rt, small_budget_profile(), 900000, false);
    const auto &first = rt.loop().entry(0);
    const auto &second = rt.loop().entry(1);
    const bool admitted = rt.loop().manualDeliver(first.destination, first.vc_serial,
        first.pc_serial, first.valve_index, 200000, 10000000, 1000000, 10);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, rt.watering().lastAdmissionStatus());
    TEST_ASSERT_TRUE(admitted);
    const irr_operation_id_t id = 1;
    WateringCoordinator::Feedback fb;
    rt.step(11, fb, nullptr, nullptr); fb.vc_open_ack = true;
    rt.step(12, fb, nullptr, nullptr);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart, (int)rt.step(13, fb, nullptr, nullptr).kind);
    irr_pc_config_t cfg{}; irr_pc_config_default(&cfg); cfg.coast_us = 0;
    irr_pc_t pc{}; irr_pc_init(&pc, &cfg);
    TEST_ASSERT_TRUE(irr_pc_reset(&pc, 0));
    const irr_pc_order_t order{rt.commandRequest().valve_index, rt.commandRequest().volume_ul,
        rt.commandRequest().deadline, 1000000};
    TEST_ASSERT_TRUE(irr_pc_start_op(&pc, &order, id, 13));
    irr_pc_inputs_t in{};
    in.now_us = 14;
    in.pressure_in_pa = irr_telemetry_t{100000, 0, IRR_QUALITY_VALID, 14};
    in.pressure_out_pa = in.pressure_in_pa;
    in.flow_lps = irr_telemetry_t{0, 0, IRR_QUALITY_VALID, 14};
    in.tank_level = irr_telemetry_t{1000, 0, IRR_QUALITY_VALID, 14};
    in.main_pump_current_ma = irr_telemetry_t{1000, 0, IRR_QUALITY_VALID, 14};
    in.flow_sensor_ok = true; in.vc_open = true; in.valve_open_feedback = true;
    irr_pc_outputs_t out{}; irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_TRUE(out.pump_on);
    TEST_ASSERT_TRUE(rt.loop().manualDeliver(second.destination, second.vc_serial,
        second.pc_serial, second.valve_index, 50000, 30000000, 1000000, 15));
    g_op_media.fault.fail_sync = true;
    TEST_ASSERT_EQUAL_INT((int)CcuRuntime::StopOperationResult::Rejected,
        (int)rt.stopOperation(id + 1, 16));
    const auto command = rt.step(17, fb, nullptr, nullptr);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop, (int)command.kind);
    TEST_ASSERT_EQUAL_UINT64(id, rt.commandRequest().operation_id);
    TEST_ASSERT_TRUE(irr_pc_stop_op(&pc, id, 17));
    in.now_us = 18; irr_pc_step(&pc, &in, &out);
    TEST_ASSERT_FALSE(out.pump_on); TEST_ASSERT_FALSE(out.valve_open);
    TEST_ASSERT_TRUE(out.terminal_stopped);
    TEST_ASSERT_FALSE(irr_pc_start_op(&pc, &order, id, 19));
}

using CleanResult = CcuRuntime::CleanRunResult;

/* Synthetic producer and media only: no host/wire adapter gains qualification. */
struct CleanFixture {
    uint8_t operations[OP_REGION];
    uint8_t configuration[8192];
    irr_media_t op_media{}, cfg_media{}, op_array{};
    irr_config_snapshot_t scratch{};
    unsigned sync_calls = 0, fail_on_sync = 0;

    void attach(CcuRuntime &rt, bool fresh, uint8_t qualification = 1,
                irr_config_policy_t policy = IRR_CONFIG_SCHEDULE, bool enable = true,
                bool second = false, uint32_t config_size = 0u)
    {
        if (config_size == 0u) config_size = sizeof(configuration);
        if (fresh) {
            memset(operations, 0xff, sizeof(operations));
            memset(configuration, 0xff, sizeof(configuration));
        }
        irr_media_init(&op_array, IRR_MEDIA_FRAM, operations, sizeof(operations), 1);
        static const irr_media_ops_t ops{
            [](void *ctx, uint32_t off, uint8_t *dst, uint32_t size) {
                return irr_media_read(&static_cast<CleanFixture *>(ctx)->op_array, off, dst, size);
            },
            [](void *ctx, uint32_t off, const uint8_t *src, uint32_t size) {
                return irr_media_write(&static_cast<CleanFixture *>(ctx)->op_array, off, src, size);
            },
            [](void *ctx, uint32_t off, uint32_t size) {
                return irr_media_erase(&static_cast<CleanFixture *>(ctx)->op_array, off, size);
            },
            [](void *ctx) {
                auto &fixture = *static_cast<CleanFixture *>(ctx);
                return ++fixture.sync_calls == fixture.fail_on_sync ? IRR_MEDIA_ERR_FAULT : IRR_MEDIA_OK;
            }
        };
        TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK, irr_media_init_backend(&op_media,
            IRR_MEDIA_FRAM, &ops, this, sizeof(operations), 1));
        irr_media_init(&cfg_media, IRR_MEDIA_FRAM, configuration, sizeof(configuration), 1);
        config_inventory(rt, second);
        TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.configureConfigurationStore(&cfg_media,
            0, config_size, scratch, qualified_config, nullptr, 0));
        if (fresh) {
            auto zone = configured_zone(policy);
            uint64_t id, revision;
            TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK,
                rt.upsertZoneConfiguration(zone, 0, id, revision, 0));
            if (second) {
                zone.vc_serial = 4; zone.outlet = 1; zone.soil_serial = 4;
                TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK,
                    rt.upsertZoneConfiguration(zone, revision, id, revision, 0));
            }
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
                irr_operation_store_provision_empty(&op_media, 0, sizeof(operations), &g_storage_identity));
        }
        uint8_t digest[32]{}; digest[0] = qualification;
        TEST_ASSERT_TRUE(rt.configureCleanQualification(digest));
        TEST_ASSERT_TRUE(rt.configureStorageIdentity(g_storage_identity));
        TEST_ASSERT_TRUE(rt.configureBudgetProfile(irr_test_budget_profile(), fresh));
        TEST_ASSERT_TRUE(rt.configureCommonMeter(true));
        TEST_ASSERT_TRUE(rt.configureFlowObservation(100000, 50000));
        TEST_ASSERT_TRUE(rt.configureOperationStore(&op_media, 0, sizeof(operations), 0));
        if (fresh) {
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
                rt.reconcileBudgetInventory(IRR_TEST_BUDGET_INVENTORY_UL, 0, true));
            if (enable) TEST_ASSERT_TRUE(rt.beginControlRun(0));
        }
        arm_config(rt);
        rt.loop().setAutomaticAdmissionEnabled(false);
    }

    void restore(const CleanFixture &source)
    {
        memcpy(operations, source.operations, sizeof(operations));
        memcpy(configuration, source.configuration, sizeof(configuration));
    }
};

static CcuRuntime::FreshSessionEvidence clean_session(irr_time_us now = 0,
                                                     uint64_t generation = 1)
{
    CcuRuntime::FreshSessionEvidence evidence{};
    evidence.pc_serial = 2;
    evidence.domain = 0x53594e5448455449ULL;
    evidence.generation = generation;
    evidence.sampled_us = now;
    evidence.qualified = true;
    evidence.bootstrap_zero = true;
    evidence.flow_pulses = 100;
    return evidence;
}

static unsigned operation_rebind_count(const CleanFixture &fixture, uint8_t record)
{
    unsigned count = 0;
    uint32_t offset = 0;
    while (offset < OP_REGION) {
        uint8_t payload[IRR_JOURNAL_MAX_PAYLOAD], kind, length;
        uint64_t sequence;
        const uint32_t size = irr_journal_decode(fixture.operations + offset,
            OP_REGION - offset, &sequence, &kind, payload, &length);
        if (size == 0u) break;
        if (kind == IRR_JOURNAL_KIND_CONFIG_REBIND && length >= 1u &&
            payload[0] == record) ++count;
        offset += size;
    }
    return count;
}

static void test_import_atomic_prepares_one_rebind_covering_the_whole_import(void)
{
    CleanFixture image; CcuRuntime rt; image.attach(rt, true);
    irr_config_snapshot_t before{}; TEST_ASSERT_TRUE(rt.configurationSnapshot(before));
    irr_config_zone_t candidate[1] = { configured_zone() };
    candidate[0].id = 1; candidate[0].dose_ul = 40000;
    const unsigned prepares = operation_rebind_count(image, 1u);
    const unsigned resolves = operation_rebind_count(image, 2u);
    uint64_t out = 0;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK,
        rt.importZoneConfigurationAtomic(candidate, 1, before.revision, out, 0));
    TEST_ASSERT_EQUAL_UINT64(2, out);
    TEST_ASSERT_EQUAL_UINT(prepares + 1u, operation_rebind_count(image, 1u));
    TEST_ASSERT_EQUAL_UINT(resolves + 1u, operation_rebind_count(image, 2u));
    TEST_ASSERT_FALSE(rt.operationStore().run_state.rebind_pending);
    TEST_ASSERT_EQUAL_UINT64(2, rt.operationStore().run_state.config_revision);
    TEST_ASSERT_EQUAL_UINT64(2, rt.effectiveConfigurationRevision());
    TEST_ASSERT_EQUAL_UINT64(160000, rt.loop().entry(0).volume_ul);
    TEST_ASSERT_EQUAL_UINT32(2, rt.loop().entry(0).config_revision);
}

static void test_import_atomic_emits_config_commit_and_reset_events(void)
{
    CleanFixture image; CcuRuntime rt; image.attach(rt, true);
    irr_config_snapshot_t before{}; TEST_ASSERT_TRUE(rt.configurationSnapshot(before));
    irr_config_zone_t candidate[1] = { configured_zone() };
    candidate[0].id = 1; candidate[0].dose_ul = 40000;
    uint64_t out = 0;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK,
        rt.importZoneConfigurationAtomic(candidate, 1, before.revision, out, 5000));
    TEST_ASSERT_EQUAL_UINT64(before.revision + 1u, out);

    irr_operation_store_event_t events[8];
    size_t count = 0u, retained = 0u;
    uint64_t next = 0u;
    bool truncated = false;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        rt.listFaultEvents(false, 0u, 8u, events, 8u, &count, &next, &retained,
                           &truncated));
    TEST_ASSERT_EQUAL_UINT32(1u, count);
    TEST_ASSERT_EQUAL_UINT8(IRR_OPERATION_EVENT_CONFIG_COMMITTED,
        events[0].event_type);
    TEST_ASSERT_EQUAL_UINT8(IRR_OPERATION_EVENT_SEVERITY_UNKNOWN, events[0].severity);
    TEST_ASSERT_EQUAL_UINT8(IRR_OPERATION_FAULT_SOURCE_OWNER, events[0].source);
    TEST_ASSERT_EQUAL_UINT32(0u, events[0].serial);
    TEST_ASSERT_EQUAL_UINT64(out, events[0].link);
    TEST_ASSERT_EQUAL_INT64(5000, events[0].time_us);
    TEST_ASSERT_EQUAL_MEMORY("import", events[0].code, 6u);

    /* Stale and invalid imports never append an audit event. */
    uint64_t rejected = 0u;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_STALE,
        rt.importZoneConfigurationAtomic(candidate, 1, before.revision, rejected, 6000));
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_INVALID,
        rt.importZoneConfigurationAtomic(nullptr, 1, out, rejected, 6000));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        rt.listFaultEvents(false, 0u, 8u, events, 8u, &count, &next, &retained,
                           &truncated));
    TEST_ASSERT_EQUAL_UINT32(1u, count);

    /* The empty-set reset path records a reset linked to its revision. */
    uint64_t reset_revision = 0u;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK,
        rt.importZoneConfigurationAtomic(nullptr, 0, out, reset_revision, 7000));
    TEST_ASSERT_EQUAL_UINT64(out + 1u, reset_revision);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        rt.listFaultEvents(false, 0u, 8u, events, 8u, &count, &next, &retained,
                           &truncated));
    TEST_ASSERT_EQUAL_UINT32(2u, count);
    TEST_ASSERT_EQUAL_UINT8(IRR_OPERATION_EVENT_CONFIG_RESET, events[0].event_type);
    TEST_ASSERT_EQUAL_UINT64(reset_revision, events[0].link);
    TEST_ASSERT_EQUAL_INT64(7000, events[0].time_us);
    TEST_ASSERT_EQUAL_MEMORY("reset", events[0].code, 5u);
    TEST_ASSERT_EQUAL_UINT8(IRR_OPERATION_EVENT_CONFIG_COMMITTED,
        events[1].event_type);
    TEST_ASSERT_EQUAL_UINT64(out, events[1].link);
}

static void test_import_atomic_event_append_failure_fences_without_rollback(void)
{
    irr_config_zone_t candidate[1] = { configured_zone() };
    candidate[0].id = 1; candidate[0].dose_ul = 40000;

    /* Probe an identical successful import to locate the audit event write. */
    uint32_t event_offset = 0u;
    irr_config_snapshot_t before{};
    {
        CleanFixture probe; CcuRuntime probe_rt; probe.attach(probe_rt, true);
        TEST_ASSERT_TRUE(probe_rt.configurationSnapshot(before));
        uint64_t probe_revision = 0u;
        TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, probe_rt.importZoneConfigurationAtomic(
            candidate, 1, before.revision, probe_revision, 5000));
        uint32_t offset = 0u;
        while (offset < OP_REGION) {
            uint8_t payload[IRR_JOURNAL_MAX_PAYLOAD], kind, length;
            uint64_t sequence;
            const uint32_t size = irr_journal_decode(probe.operations + offset,
                OP_REGION - offset, &sequence, &kind, payload, &length);
            if (size == 0u) break;
            if (kind == IRR_JOURNAL_KIND_CANONICAL_EVENT) {
                event_offset = offset;
                break;
            }
            offset += size;
        }
        TEST_ASSERT_NOT_EQUAL_UINT32(0u, event_offset);
    }

    /* Fail only that audit write: the atomic config generation still commits. */
    CleanFixture image; CcuRuntime rt; image.attach(rt, true);
    irr_config_snapshot_t current{};
    TEST_ASSERT_TRUE(rt.configurationSnapshot(current));
    TEST_ASSERT_EQUAL_UINT64(before.revision, current.revision);
    image.op_array.fault.fail_write_off = event_offset;
    uint64_t out = 0u;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_IO,
        rt.importZoneConfigurationAtomic(candidate, 1, current.revision, out, 5000));
    TEST_ASSERT_EQUAL_UINT64(0u, out);
    TEST_ASSERT_FALSE(rt.configurationReady());
    TEST_ASSERT_FALSE(rt.operationStore().ready);

    /* The durable config generation is not rolled back by the audit failure. */
    irr_config_snapshot_t after{};
    TEST_ASSERT_TRUE(rt.configurationSnapshot(after));
    TEST_ASSERT_EQUAL_UINT64(current.revision + 1u, after.revision);
    irr_fault_reset(&image.op_array.fault);
}

static void test_import_atomic_preflight_refusal_leaves_no_prepared_rebind(void)
{
    CleanFixture image; CcuRuntime rt; image.attach(rt, true);
    irr_config_snapshot_t before{}; TEST_ASSERT_TRUE(rt.configurationSnapshot(before));
    TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 5000, 30000000, 10000000, 0));
    TEST_ASSERT_TRUE(rt.watering().hasQueuedWork());
    const unsigned prepares = operation_rebind_count(image, 1u);
    irr_config_zone_t candidate[1] = { configured_zone() };
    candidate[0].id = 1; candidate[0].dose_ul = 40000;
    uint64_t out = 0;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_BUSY,
        rt.importZoneConfigurationAtomic(candidate, 1, before.revision, out, 0));
    TEST_ASSERT_EQUAL_UINT(prepares, operation_rebind_count(image, 1u));
    TEST_ASSERT_FALSE(rt.operationStore().run_state.rebind_pending);
    TEST_ASSERT_EQUAL_UINT64(before.revision, rt.effectiveConfigurationRevision());
    TEST_ASSERT_EQUAL_UINT64(200000, rt.loop().entry(0).volume_ul);
}

static void test_import_atomic_commit_refusal_cancels_prepared_rebind(void)
{
    CleanFixture image; CcuRuntime rt;
    image.attach(rt, true, 1, IRR_CONFIG_SCHEDULE, true, false,
        2u * IRR_CONFIG_SERVICE_RECORD_SIZE);
    irr_config_snapshot_t before{}; TEST_ASSERT_TRUE(rt.configurationSnapshot(before));
    TEST_ASSERT_EQUAL_UINT64(1, before.revision);
    irr_config_zone_t candidate[1] = { configured_zone() };
    candidate[0].id = 1; candidate[0].dose_ul = 40000;
    const unsigned prepares = operation_rebind_count(image, 1u);
    const unsigned resolves = operation_rebind_count(image, 2u);
    uint64_t out = 99;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_FULL,
        rt.importZoneConfigurationAtomic(candidate, 1, before.revision, out, 0));
    TEST_ASSERT_EQUAL_UINT64(99, out);
    TEST_ASSERT_FALSE(rt.operationStore().run_state.rebind_pending);
    TEST_ASSERT_EQUAL_UINT64(1, rt.operationStore().run_state.config_revision);
    TEST_ASSERT_EQUAL_UINT(prepares + 1u, operation_rebind_count(image, 1u));
    TEST_ASSERT_EQUAL_UINT(resolves + 1u, operation_rebind_count(image, 2u));
    TEST_ASSERT_EQUAL_UINT64(1, rt.effectiveConfigurationRevision());
    TEST_ASSERT_EQUAL_UINT64(200000, rt.loop().entry(0).volume_ul);
}

static void test_import_atomic_clean_frozen_refuses_without_writes(void)
{
    CleanFixture image; CcuRuntime rt; image.attach(rt, true);
    TEST_ASSERT_TRUE(rt.noteFreshSession(clean_session()));
    TEST_ASSERT_EQUAL_INT((int)CleanResult::Ok, (int)rt.closeCleanRun(true, 0));
    TEST_ASSERT_TRUE(rt.cleanRunFrozen());
    irr_config_snapshot_t before{}; TEST_ASSERT_TRUE(rt.configurationSnapshot(before));
    uint8_t media_before[sizeof(image.configuration)];
    memcpy(media_before, image.configuration, sizeof(media_before));
    irr_config_zone_t candidate[1] = { configured_zone() };
    candidate[0].id = 1; candidate[0].dose_ul = 40000;
    uint64_t out = 0;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_BUSY,
        rt.importZoneConfigurationAtomic(candidate, 1, before.revision, out, 0));
    TEST_ASSERT_EQUAL_MEMORY(media_before, image.configuration, sizeof(media_before));
    TEST_ASSERT_EQUAL_UINT64(before.revision, rt.effectiveConfigurationRevision());
    TEST_ASSERT_EQUAL_UINT64(200000, rt.loop().entry(0).volume_ul);
}

static void test_idle_recovery_requires_fresh_evidence_and_separate_explicit_open(void)
{
    CleanFixture image;
    uint64_t token;
    {
        CcuRuntime first; image.attach(first, true);
        token = first.operationStore().run_guard_id;
        TEST_ASSERT_EQUAL_UINT8(2, first.operationStore().run_state.guard_version);
    }
    CleanFixture restored; restored.restore(image);
    CcuRuntime next; restored.attach(next, false);
    TEST_ASSERT_EQUAL_INT((int)CleanResult::MissingSession, (int)next.recoverIdleRun(token, 0, 0));
    TEST_ASSERT_TRUE(next.noteFreshSession(clean_session(0, 2)));
    TEST_ASSERT_EQUAL_INT((int)CleanResult::NotOwned, (int)next.recoverIdleRun(token + 1, 0, 0));
    TEST_ASSERT_EQUAL_INT((int)CleanResult::NotOwned, (int)next.recoverIdleRun(token, 1, 0));
    const uint64_t water = next.operationStore().budget->ledger.available_ul;
    TEST_ASSERT_EQUAL_INT((int)CleanResult::Ok, (int)next.recoverIdleRun(token, 0, 0));
    const auto &store = next.operationStore();
    TEST_ASSERT_TRUE(store.run_state.recovered);
    TEST_ASSERT_TRUE(store.run_state.closed);
    TEST_ASSERT_FALSE(store.run_guard_owned);
    TEST_ASSERT_TRUE(next.cleanRunFrozen());
    TEST_ASSERT_TRUE(next.controlSuspended());
    for (size_t i = 0; i < next.commissioning().count(); ++i)
        TEST_ASSERT_FALSE(next.commissioning().at(i)->armed);
    TEST_ASSERT_EQUAL_UINT64(water, store.budget->ledger.available_ul);
    uint32_t head = store.journal.head;
    TEST_ASSERT_EQUAL_INT((int)CleanResult::Ok, (int)next.recoverIdleRun(token, 0, 1000000));
    TEST_ASSERT_EQUAL_UINT32(head, store.journal.head); /* Retry needs no invented fresh proof. */
    TEST_ASSERT_EQUAL_INT((int)CleanResult::DesiredDisabled, (int)next.openCleanRun(false, 0));
    TEST_ASSERT_EQUAL_INT((int)CleanResult::MissingSession, (int)next.openCleanRun(true, 0));
    CleanFixture again; again.restore(restored);
    CcuRuntime cold; again.attach(cold, false);
    TEST_ASSERT_TRUE(cold.operationStore().run_state.recovered);
    TEST_ASSERT_EQUAL_INT((int)CleanResult::Ok, (int)cold.recoverIdleRun(token, 0, 0));
    TEST_ASSERT_EQUAL_INT((int)CleanResult::DesiredDisabled, (int)cold.openCleanRun(false, 0));
    TEST_ASSERT_TRUE(cold.noteFreshSession(clean_session(0, 3)));
    TEST_ASSERT_EQUAL_INT((int)CleanResult::Ok, (int)cold.openCleanRun(true, 0));
    TEST_ASSERT_TRUE(cold.operationStore().run_guard_owned);
    TEST_ASSERT_EQUAL_UINT64(token + 1, cold.operationStore().run_guard_id);
}

static void test_bootstrap_off_multizone_policy_prefixes_before_either_first_open(void)
{
    for (unsigned opening = 0; opening < 2; ++opening) {
        CleanFixture image;
        CcuRuntime first;
        image.attach(first, true, 1, IRR_CONFIG_OFF, false, true);
        const uint32_t base = first.operationStore().journal.head;
        TEST_ASSERT_TRUE(first.noteFreshSession(clean_session()));
        if (opening == 0) TEST_ASSERT_TRUE(first.beginControlRun(0));
        else TEST_ASSERT_EQUAL_INT((int)CleanResult::Ok, (int)first.openCleanRun(true, 0));
        const uint32_t end = first.operationStore().journal.head;
        uint32_t prefix = base;
        unsigned prefixes = 0;
        while (prefix <= end) {
            CleanFixture cut; cut.restore(image);
            memset(cut.operations + prefix, 0xff, sizeof(cut.operations) - prefix);
            CcuRuntime cold;
            cut.attach(cold, false, 1, IRR_CONFIG_OFF, false, true);
            TEST_ASSERT_TRUE(cold.controlSuspended());
            TEST_ASSERT_TRUE(cold.noteFreshSession(clean_session(0, 2)));
            if (prefix == end) {
                TEST_ASSERT_EQUAL_INT((int)CleanResult::Ok,
                    (int)cold.recoverIdleRun(cold.operationStore().run_guard_id, 0, 0));
            } else {
                TEST_ASSERT_EQUAL_UINT64(0, cold.operationStore().run_guard_id);
                TEST_ASSERT_EQUAL_INT((int)CleanResult::Ok, (int)cold.openCleanRun(true, 0));
            }
            uint8_t digest[32];
            TEST_ASSERT_TRUE(cold.loop().retainedPolicyDigest(digest));
            ++prefixes;
            if (prefix == end) break;
            uint8_t payload[IRR_JOURNAL_MAX_PAYLOAD], kind, len;
            uint64_t seq;
            const uint32_t n = irr_journal_decode(image.operations + prefix, end - prefix,
                &seq, &kind, payload, &len);
            TEST_ASSERT_NOT_EQUAL_UINT32(0, n);
            prefix += n;
        }
        TEST_ASSERT_EQUAL_UINT32(4, prefixes); /* zero/one/two baseline zones, then guard */
    }
}

static void test_bound_idle_edit_close_and_every_cross_journal_record_prefix(void)
{
    CleanFixture before, after;
    CcuRuntime rt; before.attach(rt, true);
    memcpy(after.configuration, before.configuration, sizeof(after.configuration));
    const uint32_t start = rt.operationStore().journal.head;
    auto zone = configured_zone(); zone.id = 1; zone.dose_ul = 40000;
    uint64_t id, revision;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(zone, 1, id, revision, 0));
    TEST_ASSERT_EQUAL_UINT64(2, rt.operationStore().run_state.config_revision);
    TEST_ASSERT_FALSE(rt.operationStore().run_state.rebind_pending);
    const uint32_t end = rt.operationStore().journal.head;
    uint32_t prefix = start;
    bool prepared = false;
    unsigned checked = 0;
    while (prefix <= end) {
        for (unsigned new_config = 0; new_config < 2; ++new_config) {
            /* New config cannot precede prepare; old config cannot follow new policy/commit. */
            if ((new_config && !prepared) || (!new_config && prefix == end)) continue;
            CleanFixture cut; cut.restore(before);
            if (!new_config) memcpy(cut.configuration, after.configuration, sizeof(cut.configuration));
            memset(cut.operations + prefix, 0xff, sizeof(cut.operations) - prefix);
            CcuRuntime cold; cut.attach(cold, false);
            TEST_ASSERT_TRUE(cold.controlSuspended());
            TEST_ASSERT_FALSE(cold.operationStore().run_state.rebind_pending);
            TEST_ASSERT_EQUAL_UINT64(new_config ? 2 : 1, cold.operationStore().run_state.config_revision);
            TEST_ASSERT_TRUE(cold.noteFreshSession(clean_session(0, 2)));
            TEST_ASSERT_EQUAL_INT((int)CleanResult::Ok,
                (int)cold.recoverIdleRun(cold.operationStore().run_guard_id, 0, 0));
            ++checked;
        }
        if (prefix == end) break;
        uint8_t payload[128], kind, len; uint64_t seq;
        uint32_t n = irr_journal_decode(before.operations + prefix, end - prefix, &seq, &kind, payload, &len);
        TEST_ASSERT_NOT_EQUAL_UINT32(0, n);
        if (kind == IRR_JOURNAL_KIND_CONFIG_REBIND && payload[0] == 1) prepared = true;
        prefix += n;
    }
    TEST_ASSERT_TRUE(checked >= 5);
    TEST_ASSERT_TRUE(rt.noteFreshSession(clean_session()));
    TEST_ASSERT_EQUAL_INT((int)CleanResult::Ok, (int)rt.closeCleanRun(false, 0));
    CleanFixture closed; closed.restore(before);
    CcuRuntime cold; closed.attach(cold, false);
    TEST_ASSERT_TRUE(cold.operationStore().run_state.closed);
    TEST_ASSERT_EQUAL_UINT64(2, cold.operationStore().run_state.close.config_revision);
}

static void test_bound_multizone_revision_edit_preserves_recurrence_exclusions(void)
{
    CleanFixture image;
    CcuRuntime rt; image.attach(rt, true, 1, IRR_CONFIG_SCHEDULE, true, true);
    irr_calendar_t civil{};
    civil.year = 2026; civil.month = 1; civil.day = 1; civil.hour = 7; civil.valid = true;
    TEST_ASSERT_TRUE(rt.syncClock(IRR_CLOCK_SRC_RTC, civil, 0, 0, 0));
    civil.hour = 6;
    const int64_t excluded = irr_calendar_to_epoch(&civil);
    rt.loop().setAutomaticAdmissionEnabled(true);
    WateringCoordinator::Feedback feedback;
    rt.step(0, feedback, nullptr, nullptr);
    TEST_ASSERT_FALSE(rt.watering().active());
    auto zone = configured_zone(); zone.id = 1; zone.dose_ul = 40000;
    uint64_t id, revision;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(zone, 2, id, revision, 0));
    TEST_ASSERT_EQUAL_UINT64(3, revision);
    for (size_t i = 0; i < 2; ++i) {
        int64_t next;
        TEST_ASSERT_TRUE(rt.loop().nextScheduledOccurrence(i, excluded, &next, nullptr));
        TEST_ASSERT_TRUE(next > excluded);
    }
    CleanFixture restored; restored.restore(image);
    CcuRuntime cold; restored.attach(cold, false, 1, IRR_CONFIG_SCHEDULE, false, true);
    TEST_ASSERT_EQUAL_UINT64(3, cold.operationStore().run_state.config_revision);
    TEST_ASSERT_EQUAL_UINT32(2, cold.loop().entryCount());
    for (size_t i = 0; i < 2; ++i) {
        int64_t next;
        TEST_ASSERT_TRUE(cold.loop().nextScheduledOccurrence(i, excluded, &next, nullptr));
        TEST_ASSERT_TRUE(next > excluded);
        TEST_ASSERT_EQUAL_UINT32(3, cold.loop().entry(i).config_revision);
    }
    TEST_ASSERT_TRUE(cold.noteFreshSession(clean_session(0, 2)));
    TEST_ASSERT_EQUAL_INT((int)CleanResult::Ok,
        (int)cold.recoverIdleRun(cold.operationStore().run_guard_id, 0, 0));
}

static void test_idle_recovery_config_revocation_and_wet_crash_remain_fenced(void)
{
    for (unsigned variant = 0; variant < 4; ++variant) {
        CleanFixture image;
        uint64_t token;
        {
            CcuRuntime first; image.attach(first, true);
            token = first.operationStore().run_guard_id;
            if (variant == 1) first.abortAll(0);
            if (variant == 2) {
                irr_operation_key_t key{}; key.bytes[0] = 4;
                irr_operation_view_t view{}; bool duplicate;
                TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
                    first.startClientOperation(1, 1, key, 0, view, duplicate));
                auto &store = const_cast<irr_operation_store_t &>(first.operationStore());
                TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
                    irr_operation_store_dispatch_intent(&store, view.id, IRR_OP_PHASE_OPENING, 0, nullptr));
            }
        }
        CleanFixture restored; restored.restore(image);
        CcuRuntime cold; restored.attach(cold, false, variant == 0 ? 2 : 1);
        TEST_ASSERT_TRUE(cold.noteFreshSession(clean_session(0, 2)));
        if (variant == 3) {
            auto &store = const_cast<irr_operation_store_t &>(cold.operationStore());
            store.budget->ledger.tank_known = false;
        }
        const auto result = cold.recoverIdleRun(token, cold.operationStore().next_id - 1, 0);
        TEST_ASSERT_NOT_EQUAL((int)CleanResult::Ok, (int)result);
        TEST_ASSERT_FALSE(cold.operationStore().run_state.recovered);
        TEST_ASSERT_TRUE(cold.controlSuspended());
        if (variant == 2) TEST_ASSERT_TRUE(cold.recoveryRequired());
    }
}

static void test_idle_recovery_sync_failure_is_fenced_but_audit_survives_cold_readback(void)
{
    CleanFixture image;
    { CcuRuntime first; image.attach(first, true); }
    CleanFixture restored; restored.restore(image);
    CcuRuntime cold; restored.attach(cold, false);
    TEST_ASSERT_TRUE(cold.noteFreshSession(clean_session(0, 2)));
    restored.fail_on_sync = restored.sync_calls + 1;
    const auto token = cold.operationStore().run_guard_id;
    TEST_ASSERT_EQUAL_INT((int)CleanResult::Storage, (int)cold.recoverIdleRun(token, 0, 0));
    TEST_ASSERT_TRUE(cold.cleanRunFrozen());
    TEST_ASSERT_FALSE(cold.operationStoreReady());
    TEST_ASSERT_TRUE(cold.controlSuspended());
    CleanFixture again; again.restore(restored);
    CcuRuntime next; again.attach(next, false);
    TEST_ASSERT_TRUE(next.operationStore().run_state.recovered);
    TEST_ASSERT_EQUAL_INT((int)CleanResult::Ok, (int)next.recoverIdleRun(token, 0, 0));
    TEST_ASSERT_FALSE(next.operationStore().run_guard_owned);
}

static void test_clean_three_cold_cycles_are_read_only_until_qualified_open(void)
{
    CleanFixture image;
    {
        CcuRuntime first; image.attach(first, true);
        TEST_ASSERT_TRUE(first.noteFreshSession(clean_session()));
        TEST_ASSERT_EQUAL_INT((int)CleanResult::Ok, (int)first.closeCleanRun(true, 0));
    }
    uint64_t previous_token = 0;
    for (uint64_t cycle = 1; cycle <= 3; ++cycle) {
        CleanFixture restored; restored.restore(image);
        CcuRuntime next; restored.attach(next, false);
        TEST_ASSERT_EQUAL_MEMORY(image.operations, restored.operations, OP_REGION);
        TEST_ASSERT_EQUAL_MEMORY(image.configuration, restored.configuration, sizeof(image.configuration));
        TEST_ASSERT_TRUE(next.cleanRunFrozen());
        TEST_ASSERT_TRUE(next.controlSuspended());
        TEST_ASSERT_FALSE(next.bootReady(0));
        TEST_ASSERT_EQUAL_INT((int)CleanResult::MissingSession, (int)next.openCleanRun(false, 0));
        TEST_ASSERT_EQUAL_MEMORY(image.operations, restored.operations, OP_REGION);
        TEST_ASSERT_TRUE(next.noteFreshSession(clean_session(0, cycle + 1)));
        TEST_ASSERT_EQUAL_INT((int)CleanResult::Ok, (int)next.openCleanRun(false, 0));
        TEST_ASSERT_TRUE(next.bootReady(0));
        TEST_ASSERT_FALSE(next.cleanRunFrozen());
        TEST_ASSERT_TRUE(next.operationStore().run_guard_id > previous_token);
        previous_token = next.operationStore().run_guard_id;
        TEST_ASSERT_TRUE(next.loop().automaticAdmissionEnabled());
        TEST_ASSERT_EQUAL_INT((int)CleanResult::Ok, (int)next.closeCleanRun(true, 0));
        irr_operation_store_run_state_t state{};
        TEST_ASSERT_TRUE(irr_operation_store_run_state(&next.operationStore(), &state));
        TEST_ASSERT_TRUE(state.closed);
        TEST_ASSERT_EQUAL_UINT32(1, state.close.policy_count);
        uint8_t digest[32];
        TEST_ASSERT_TRUE(next.loop().retainedPolicyDigest(digest));
        TEST_ASSERT_EQUAL_MEMORY(digest, state.close.policy_digest, sizeof(digest));
        image.restore(restored);
    }
}

static void test_clean_desired_disabled_requires_explicit_qualified_enable(void)
{
    CleanFixture image;
    {
        CcuRuntime first; image.attach(first, true);
        TEST_ASSERT_TRUE(first.noteFreshSession(clean_session()));
        TEST_ASSERT_EQUAL_INT((int)CleanResult::Ok, (int)first.closeCleanRun(false, 0));
    }
    CleanFixture restored; restored.restore(image);
    CcuRuntime next; restored.attach(next, false);
    TEST_ASSERT_EQUAL_INT((int)CleanResult::DesiredDisabled, (int)next.openCleanRun(false, 0));
    TEST_ASSERT_EQUAL_INT((int)CleanResult::MissingSession, (int)next.openCleanRun(true, 0));
    TEST_ASSERT_TRUE(next.noteFreshSession(clean_session(0, 2)));
    TEST_ASSERT_EQUAL_INT((int)CleanResult::DesiredDisabled, (int)next.openCleanRun(false, 0));
    TEST_ASSERT_EQUAL_MEMORY(image.operations, restored.operations, OP_REGION);
    TEST_ASSERT_EQUAL_INT((int)CleanResult::Ok, (int)next.openCleanRun(true, 0));
}

static void test_clean_missing_stale_wrong_scope_and_unqualified_sessions_stay_fenced(void)
{
    for (unsigned fault = 0; fault < 5; ++fault) {
        CleanFixture fixture; CcuRuntime rt; fixture.attach(rt, true);
        auto evidence = clean_session();
        if (fault == 1) evidence.pc_serial = 1; // VC is not a PC scope
        if (fault == 2) evidence.qualified = false;
        if (fault == 3) evidence.generation = 0;
        if (fault != 0) TEST_ASSERT_EQUAL_INT(fault == 4, rt.noteFreshSession(evidence));
        const irr_time_us now = fault == 4 ? 50001 : 0;
        TEST_ASSERT_EQUAL_INT((int)(fault == 4 ? CleanResult::StaleSession : CleanResult::MissingSession),
            (int)rt.closeCleanRun(true, now));
        TEST_ASSERT_TRUE(rt.cleanRunFrozen());
        TEST_ASSERT_FALSE(rt.loop().manualDeliver(0, 1, 2, 0, 5000, 30000000, 10000000, now));
    }
}

static void test_clean_changed_session_without_zero_proof_revokes_quiescence(void)
{
    CleanFixture fixture; CcuRuntime rt; fixture.attach(rt, true);
    TEST_ASSERT_TRUE(rt.noteFreshSession(clean_session()));
    auto changed = clean_session(1, 2); changed.bootstrap_zero = false;
    TEST_ASSERT_TRUE(rt.noteFreshSession(changed));
    TEST_ASSERT_EQUAL_INT((int)CleanResult::Quiescence, (int)rt.closeCleanRun(true, 1));
    changed.sampled_us = 2; changed.bootstrap_zero = true;
    TEST_ASSERT_TRUE(rt.noteFreshSession(changed));
    TEST_ASSERT_EQUAL_INT((int)CleanResult::Ok, (int)rt.closeCleanRun(true, 2));
    TEST_ASSERT_EQUAL_INT((int)CleanResult::MissingSession, (int)rt.openCleanRun(true, 2));
}

static void test_clean_counter_update_invalidates_without_feedback_step(void)
{
    for (unsigned variant = 0; variant < 3; ++variant) {
        CleanFixture fixture; CcuRuntime rt; fixture.attach(rt, true);
        TEST_ASSERT_TRUE(rt.noteFreshSession(clean_session(10)));
        auto changed = clean_session(variant == 1 ? 10 : variant == 2 ? 9 : 11);
        changed.bootstrap_zero = false;
        changed.flow_pulses = 101;
        TEST_ASSERT_FALSE(rt.noteFreshSession(changed));
        TEST_ASSERT_NOT_EQUAL((int)CleanResult::Ok, (int)rt.closeCleanRun(true, 11));
        TEST_ASSERT_TRUE(rt.controlSuspended());
        irr_operation_store_run_state_t state{};
        TEST_ASSERT_TRUE(irr_operation_store_run_state(&rt.operationStore(), &state));
        TEST_ASSERT_TRUE(state.revoked);
    }
}

static void test_clean_closed_observed_flow_durably_revokes_old_close(void)
{
    CleanFixture image;
    {
        CcuRuntime rt; image.attach(rt, true);
        TEST_ASSERT_TRUE(rt.noteFreshSession(clean_session()));
        TEST_ASSERT_EQUAL_INT((int)CleanResult::Ok, (int)rt.closeCleanRun(true, 0));
        auto changed = clean_session(1); changed.bootstrap_zero = false; changed.flow_pulses = 101;
        TEST_ASSERT_FALSE(rt.noteFreshSession(changed));
        TEST_ASSERT_TRUE(rt.noteFreshSession(clean_session(2, 2)));
        TEST_ASSERT_EQUAL_INT((int)CleanResult::Revoked, (int)rt.openCleanRun(true, 2));
        irr_operation_store_run_state_t state{};
        TEST_ASSERT_TRUE(irr_operation_store_run_state(&rt.operationStore(), &state));
        TEST_ASSERT_TRUE(state.revoked);
    }
    CleanFixture restored; restored.restore(image);
    CcuRuntime next; restored.attach(next, false);
    TEST_ASSERT_TRUE(next.noteFreshSession(clean_session(0, 3)));
    TEST_ASSERT_NOT_EQUAL((int)CleanResult::Ok, (int)next.openCleanRun(true, 0));
    TEST_ASSERT_TRUE(next.controlSuspended());
}

static void test_clean_future_sample_cannot_authorize_close(void)
{
    CleanFixture fixture; CcuRuntime rt; fixture.attach(rt, true);
    TEST_ASSERT_TRUE(rt.noteFreshSession(clean_session(100)));
    TEST_ASSERT_EQUAL_INT((int)CleanResult::StaleSession, (int)rt.closeCleanRun(true, 0));
    TEST_ASSERT_TRUE(rt.controlSuspended() || rt.cleanRunFrozen());
    TEST_ASSERT_EQUAL_INT((int)CleanResult::Quiescence, (int)rt.closeCleanRun(true, 100));
}

static void test_clean_stop_flow_renews_after_idle_but_not_after_gap_or_flow(void)
{
    for (unsigned variant = 0; variant < 3; ++variant) {
        CleanFixture fixture; CcuRuntime rt; fixture.attach(rt, true);
        TEST_ASSERT_TRUE(rt.noteFreshSession(clean_session()));
        TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 5000, 30000000, 10000000, 0));
        WateringCoordinator::Feedback fb;
        (void)rt.step(0, fb, nullptr, nullptr);
        fb.vc_open_ack = true;
        (void)rt.step(1000, fb, nullptr, nullptr);
        TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart, (int)rt.step(2000, fb, nullptr, nullptr).kind);
        fb = WateringCoordinator::Feedback{};
        fb.pc_dose_complete = true; fb.pc_dose_ul = 5000; fb.pc_dose_validity = IRR_VALIDITY_VALID;
        TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop, (int)rt.step(3000, fb, nullptr, nullptr).kind);
        fb.pc_terminal = true;
        TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose, (int)rt.step(4000, fb, nullptr, nullptr).kind);
        fb.vc_closed_ack = true;
        for (irr_time_us now = 5000; now <= 130000; now += 25000) {
            auto e = clean_session(now); e.bootstrap_zero = false;
            TEST_ASSERT_TRUE(rt.noteFreshSession(e));
            synthetic_quiet_sample(fb, now, 100);
            (void)rt.step(now, fb, nullptr, nullptr);
        }
        TEST_ASSERT_FALSE(rt.watering().active());
        WateringCoordinator::QuiescenceCertificate certificate;
        TEST_ASSERT_TRUE(rt.watering().quiescenceCertificate(2, 130000, certificate));
        TEST_ASSERT_EQUAL_UINT8(IRR_OPERATION_STORE_QUIESCENCE_STOP_FLOW, certificate.basis);
        for (irr_time_us now = 155000; now <= 530000; now += 25000) {
            auto e = clean_session(now); e.bootstrap_zero = false;
            TEST_ASSERT_TRUE(rt.noteFreshSession(e));
        }
        irr_time_us close_us = 530000;
        if (variant != 0) {
            close_us = variant == 1 ? 590001 : 530001;
            auto e = clean_session(close_us); e.bootstrap_zero = false;
            if (variant == 2) ++e.flow_pulses;
            TEST_ASSERT_EQUAL_INT(variant != 2, rt.noteFreshSession(e));
        }
        TEST_ASSERT_EQUAL_INT(variant == 0,
            rt.closeCleanRun(true, close_us) == CleanResult::Ok);
    }
}

static void test_clean_freezes_configuration_and_qualification_digest_mismatch(void)
{
    CleanFixture image;
    {
        CcuRuntime first; image.attach(first, true);
        TEST_ASSERT_TRUE(first.noteFreshSession(clean_session()));
        TEST_ASSERT_EQUAL_INT((int)CleanResult::Ok, (int)first.closeCleanRun(true, 0));
        auto zone = configured_zone(); zone.id = 1; zone.dose_ul = 40000;
        uint64_t id = 1, revision = 1;
        TEST_ASSERT_EQUAL_INT(IRR_CONFIG_BUSY,
            first.upsertZoneConfiguration(zone, 1, id, revision, 0));
        TEST_ASSERT_FALSE(first.loop().rearmMoisture(0, 0));
        TEST_ASSERT_FALSE(first.beginControlRun(0));
    }
    CleanFixture restored; restored.restore(image);
    CcuRuntime next; restored.attach(next, false, 2);
    TEST_ASSERT_TRUE(next.noteFreshSession(clean_session(0, 2)));
    TEST_ASSERT_EQUAL_INT((int)CleanResult::Configuration, (int)next.openCleanRun(true, 0));
    TEST_ASSERT_EQUAL_MEMORY(image.operations, restored.operations, OP_REGION);
    TEST_ASSERT_TRUE(next.controlSuspended());
}

static void test_clean_busy_close_preserves_live_delivery_and_safe_stop(void)
{
    CleanFixture fixture; CcuRuntime rt; fixture.attach(rt, true);
    TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 5000, 30000000, 10000000, 0));
    WateringCoordinator::Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)rt.step(0, fb, nullptr, nullptr).kind);
    fb.vc_open_ack = true;
    (void)rt.step(1000, fb, nullptr, nullptr);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart, (int)rt.step(2000, fb, nullptr, nullptr).kind);
    const auto id = rt.watering().current().operation_id;
    const uint32_t head = rt.operationStore().journal.head;
    TEST_ASSERT_EQUAL_INT((int)CleanResult::Busy, (int)rt.closeCleanRun(true, 3000));
    TEST_ASSERT_EQUAL_UINT32(head, rt.operationStore().journal.head);
    TEST_ASSERT_FALSE(rt.cleanRunFrozen());
    TEST_ASSERT_EQUAL_UINT64(id, rt.watering().current().operation_id);
    TEST_ASSERT_EQUAL_INT((int)CcuRuntime::StopOperationResult::ActiveStopAccepted,
        (int)rt.stopOperation(id, 3000));
    WateringCoordinator::Feedback stopped;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop, (int)rt.step(3000, stopped, nullptr, nullptr).kind);
    stopped.pc_terminal = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose, (int)rt.step(4000, stopped, nullptr, nullptr).kind);
    stopped.vc_closed_ack = true;
    stopped.common_flow_validity = IRR_VALIDITY_VALID;
    stopped.common_flow_pulses = 100;
    for (irr_time_us now = 5000; now <= 205000 && rt.watering().phase() != DeliveryPhase::Idle; now += 25000) {
        stopped.common_flow_sampled_us = now;
        const auto command = rt.step(now, stopped, nullptr, nullptr);
        TEST_ASSERT_TRUE(command.kind == WcCmdKind::None || command.kind == WcCmdKind::VcClose ||
                         command.kind == WcCmdKind::PcStop);
    }
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Idle, (int)rt.watering().phase());
    irr_operation_store_entry_t terminal{};
    TEST_ASSERT_TRUE(irr_operation_store_get(&rt.operationStore(), id, &terminal));
    TEST_ASSERT_TRUE(terminal.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_UNCERTAIN, terminal.view.outcome);
    irr_budget_t budget{};
    TEST_ASSERT_TRUE(rt.budgetSnapshot(budget));
    TEST_ASSERT_FALSE(budget.tank_known);
    TEST_ASSERT_TRUE(rt.noteFreshSession(clean_session(205000)));
    TEST_ASSERT_NOT_EQUAL((int)CleanResult::Ok, (int)rt.closeCleanRun(true, 205000));
}

static void test_clean_close_policy_and_close_sync_faults_fence_admission(void)
{
    for (unsigned close_record = 0; close_record < 2; ++close_record) {
        CleanFixture fixture; CcuRuntime rt; fixture.attach(rt, true);
        TEST_ASSERT_TRUE(rt.noteFreshSession(clean_session()));
        fixture.fail_on_sync = fixture.sync_calls + 1 + close_record;
        TEST_ASSERT_EQUAL_INT((int)CleanResult::Storage, (int)rt.closeCleanRun(true, 0));
        TEST_ASSERT_TRUE(rt.cleanRunFrozen());
        TEST_ASSERT_TRUE(rt.controlSuspended());
        TEST_ASSERT_FALSE(rt.bootReady(0));
        TEST_ASSERT_FALSE(rt.loop().manualDeliver(0, 1, 2, 0, 5000, 30000000, 10000000, 0));
        rt.abortAll(0);
        TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None,
            (int)rt.step(0, WateringCoordinator::Feedback{}, nullptr, nullptr).kind);
    }
}

static void test_clean_open_sync_fault_fences_and_closed_abort_is_durable(void)
{
    for (unsigned abort = 0; abort < 2; ++abort) {
        CleanFixture image;
        {
            CcuRuntime first; image.attach(first, true);
            TEST_ASSERT_TRUE(first.noteFreshSession(clean_session()));
            TEST_ASSERT_EQUAL_INT((int)CleanResult::Ok, (int)first.closeCleanRun(true, 0));
            if (abort) first.abortAll(0);
        }
        CleanFixture restored; restored.restore(image);
        CcuRuntime next; restored.attach(next, false);
        TEST_ASSERT_TRUE(next.noteFreshSession(clean_session(0, 2)));
        if (abort) {
            irr_operation_store_run_state_t state{};
            TEST_ASSERT_TRUE(irr_operation_store_run_state(&next.operationStore(), &state));
            TEST_ASSERT_TRUE(state.revoked);
        }
        if (!abort) restored.op_media.fault.fail_sync = true;
        TEST_ASSERT_EQUAL_INT((int)CleanResult::Storage,
            (int)next.openCleanRun(true, 0));
        TEST_ASSERT_TRUE(next.controlSuspended());
        TEST_ASSERT_FALSE(next.bootReady(0));
        TEST_ASSERT_FALSE(next.loop().manualDeliver(0, 1, 2, 0, 5000, 30000000, 10000000, 0));
    }
}

static void test_clean_moisture_policy_survives_close_cold_open_without_reset(void)
{
    CleanFixture image;
    irr_moisture_t before{};
    {
        CcuRuntime first; image.attach(first, true, 1, IRR_CONFIG_MOISTURE);
        TEST_ASSERT_TRUE(first.noteFreshSession(clean_session()));
        first.loop().setAutomaticAdmissionEnabled(true);
        WateringCoordinator::Feedback fb;
        (void)first.step(0, fb, dry_fixture_sample, nullptr);
        TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen,
            (int)first.step(1000, fb, dry_fixture_sample, nullptr).kind);
        TEST_ASSERT_TRUE(first.loop().pendingPolicy());
        const uint32_t head = first.operationStore().journal.head;
        TEST_ASSERT_EQUAL_INT((int)CleanResult::Busy, (int)first.closeCleanRun(true, 1000));
        TEST_ASSERT_EQUAL_UINT32(head, first.operationStore().journal.head);
        fb.vc_open_ack = true;
        (void)first.step(2000, fb, dry_fixture_sample, nullptr);
        TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart,
            (int)first.step(3000, fb, dry_fixture_sample, nullptr).kind);
        first.loop().setAutomaticAdmissionEnabled(false);
        fb = WateringCoordinator::Feedback{};
        fb.pc_dose_complete = true; fb.pc_dose_ul = 200000;
        fb.pc_dose_validity = IRR_VALIDITY_VALID;
        TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop,
            (int)first.step(4000, fb, nullptr, nullptr).kind);
        fb.pc_terminal = true;
        TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose,
            (int)first.step(5000, fb, nullptr, nullptr).kind);
        fb.vc_closed_ack = true;
        for (irr_time_us now = 6000; now <= 131000; now += 25000) {
            auto evidence = clean_session(now); evidence.bootstrap_zero = false;
            TEST_ASSERT_TRUE(first.noteFreshSession(evidence));
            synthetic_quiet_sample(fb, now, 100);
            (void)first.step(now, fb, nullptr, nullptr);
        }
        TEST_ASSERT_FALSE(first.watering().active());
        TEST_ASSERT_FALSE(first.loop().pendingPolicy());
        TEST_ASSERT_TRUE(first.loop().moistureState(0, before));
        TEST_ASSERT_EQUAL_UINT64(200000, before.reserved_ul);
        TEST_ASSERT_EQUAL_UINT32(1, before.campaign_doses);
        TEST_ASSERT_EQUAL_INT(IRR_MOISTURE_AWAITING_SOAK, before.state);
        TEST_ASSERT_TRUE(first.noteFreshSession(clean_session(131000)));
        TEST_ASSERT_EQUAL_INT((int)CleanResult::Ok, (int)first.closeCleanRun(true, 131000));
    }
    CleanFixture restored; restored.restore(image);
    CcuRuntime next; restored.attach(next, false);
    TEST_ASSERT_EQUAL_MEMORY(image.operations, restored.operations, OP_REGION);
    TEST_ASSERT_TRUE(next.noteFreshSession(clean_session(0, 2)));
    TEST_ASSERT_EQUAL_INT((int)CleanResult::Ok, (int)next.openCleanRun(false, 0));
    irr_moisture_t after{};
    TEST_ASSERT_TRUE(next.loop().moistureState(0, after));
    TEST_ASSERT_EQUAL_UINT64(before.reserved_ul, after.reserved_ul);
    TEST_ASSERT_EQUAL_UINT32(before.doses_reserved, after.doses_reserved);
    TEST_ASSERT_EQUAL_UINT64(before.campaign_ul, after.campaign_ul);
    TEST_ASSERT_EQUAL_UINT32(before.campaign_doses, after.campaign_doses);
    TEST_ASSERT_EQUAL_INT64(before.soak_duration_us, after.soak_duration_us);
    TEST_ASSERT_EQUAL_INT(before.state, after.state);
    (void)next.step(0, WateringCoordinator::Feedback{}, dry_fixture_sample, nullptr);
    TEST_ASSERT_FALSE(next.watering().active());
    TEST_ASSERT_EQUAL_UINT32(0, next.loop().dosesReleased());
}

static void test_clean_configuration_authority_and_known_budget_are_required(void)
{
    {
        CcuRuntime rt;
        uint8_t qualification[32]{}; qualification[0] = 1;
        TEST_ASSERT_TRUE(rt.configureCleanQualification(qualification));
        configure_operation_store(rt); commission_runtime(rt);
        TEST_ASSERT_EQUAL_INT((int)CleanResult::Configuration, (int)rt.closeCleanRun(true, 0));
    }
}

static irr_ccu_readiness_t pure_readiness(const CcuRuntime &rt, irr_time_us now, uint64_t zone)
{
    unsigned char owner_before[sizeof(CcuRuntime)];
    memcpy(owner_before, &rt, sizeof(rt));
    irr_ccu_readiness_t snapshot{};
    TEST_ASSERT_TRUE(rt.readinessSnapshot(now, zone, snapshot));
    /* Includes operation IDs, journal cursors, budget, config, policy state,
     * cached boot verdicts, run ownership and all coordinator state. */
    TEST_ASSERT_EQUAL_MEMORY(owner_before, &rt, sizeof(rt));
    return snapshot;
}

static void test_readiness_unconfigured_boot_and_bad_zone_are_pure_diagnostics(void)
{
    CcuRuntime rt;
    auto s = pure_readiness(rt, 0, 42);
    TEST_ASSERT_TRUE(s.readable);
    TEST_ASSERT_FALSE(s.store_ready);
    TEST_ASSERT_FALSE(s.configuration_ready);
    TEST_ASSERT_FALSE(s.boot_checks_passed);
    TEST_ASSERT_FALSE(s.budget_known);
    TEST_ASSERT_FALSE(s.clock_valid);
    TEST_ASSERT_FALSE(s.global_ready);
    TEST_ASSERT_FALSE(s.eligibility_complete);
    TEST_ASSERT_FALSE(s.admission_eligible);
    TEST_ASSERT_FALSE(s.selected_zone.exists);
    TEST_ASSERT_TRUE(s.selected_zone.reasons & IRR_CCU_READINESS_ZONE_MISSING);
    TEST_ASSERT_TRUE(s.reasons & IRR_CCU_READINESS_STORE);
    rt.recordBootCheck(IRR_CCU_BOOT_CHECK_IDENTITY, true, 0);
    rt.recordBootCheck(IRR_CCU_BOOT_CHECK_CONFIG, true, 0);
    rt.recordBootCheck(IRR_CCU_BOOT_CHECK_BUS, true, 0);
    s = pure_readiness(rt, 0, 0);
    TEST_ASSERT_FALSE(s.boot_checks_passed);
    TEST_ASSERT_FALSE(rt.boot().ready());
    s.readable = false;
    TEST_ASSERT_FALSE(rt.readinessSnapshot(-1, 0, s));
    TEST_ASSERT_FALSE(s.readable);
    TEST_ASSERT_FALSE(rt.readinessSnapshot(IRR_TIME_NEVER, 0, s));
    TEST_ASSERT_FALSE(irr_ccu_runtime_readiness_snapshot(UINT64_MAX, 0, &s));
    TEST_ASSERT_FALSE(irr_ccu_runtime_readiness_snapshot(0, 0, nullptr));
}

static void test_absent_manual_policy_blocks_start(void)
{
    CcuRuntime rt;
    configure_operation_store(rt); config_inventory(rt); attach_config(rt);
    auto z = configured_zone(); z.manual_dose_ul = 0; z.manual_max_runtime_us = 0;
    uint64_t id = 0, rev = 0;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(z, 0, id, rev, 0));
    TEST_ASSERT_EQUAL_UINT64(1, id);
    arm_config(rt); rt.loop().setAutomaticAdmissionEnabled(false);
    irr_operation_key_t key{}; key.bytes[0] = 1;
    irr_operation_view_t view{}; bool duplicate = false;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_ARGUMENT,
        rt.startClientOperation(id, rev, key, 10, view, duplicate));
}

static void test_configured_off_disables_zone_readiness(void)
{
    CcuRuntime rt;
    config_inventory(rt); attach_config(rt);
    auto z = configured_zone(); z.enabled = 0;
    uint64_t id = 0, rev = 0;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(z, 0, id, rev, 0));
    TEST_ASSERT_EQUAL_UINT64(1, id);
    arm_config(rt);
    auto s = pure_readiness(rt, 10, 1);
    TEST_ASSERT_TRUE(s.selected_zone.exists);
    TEST_ASSERT_TRUE(s.selected_zone.commissioned);
    TEST_ASSERT_FALSE(s.selected_zone.enabled);
    TEST_ASSERT_TRUE(s.selected_zone.reasons & IRR_CCU_READINESS_ZONE_DISABLED);
}

static void test_readiness_live_gates_stale_clock_and_scoped_zone_inhibits(void)
{
    CcuRuntime rt; client_fixture(rt);
    uint8_t journal_before[OP_REGION], config_before[sizeof(config_bytes)];
    memcpy(journal_before, g_op_backing, sizeof(journal_before));
    memcpy(config_before, config_bytes, sizeof(config_before));
    auto s = pure_readiness(rt, 10, 1);
    TEST_ASSERT_TRUE(s.store_ready);
    TEST_ASSERT_TRUE(s.configuration_ready);
    TEST_ASSERT_TRUE(s.boot_checks_passed);
    TEST_ASSERT_TRUE(s.run_owned);
    TEST_ASSERT_TRUE(s.budget_configured);
    TEST_ASSERT_TRUE(s.budget_known);
    TEST_ASSERT_TRUE(s.inventory_seen);
    TEST_ASSERT_FALSE(s.budget_uncertain);
    TEST_ASSERT_TRUE(s.clock_valid);
    TEST_ASSERT_TRUE(s.global_ready);
    TEST_ASSERT_EQUAL_UINT64(1, s.effective_revision);
    TEST_ASSERT_TRUE(s.selected_zone.exists);
    TEST_ASSERT_TRUE(s.selected_zone.commissioned);
    TEST_ASSERT_TRUE(s.selected_zone.enabled);
    TEST_ASSERT_TRUE(s.selected_zone.configured);
    TEST_ASSERT_TRUE(s.selected_zone.armed);
    TEST_ASSERT_TRUE(s.selected_zone.reachable);
    TEST_ASSERT_EQUAL_UINT32(0, s.selected_zone.reasons);
    TEST_ASSERT_FALSE(s.eligibility_complete);
    TEST_ASSERT_FALSE(s.admission_eligible);
    TEST_ASSERT_EQUAL_MEMORY(journal_before, g_op_backing, sizeof(journal_before));
    TEST_ASSERT_EQUAL_MEMORY(config_before, config_bytes, sizeof(config_before));

    s = pure_readiness(rt, 3600000001LL, 1);
    TEST_ASSERT_FALSE(s.clock_valid);
    TEST_ASSERT_TRUE(s.reasons & IRR_CCU_READINESS_CLOCK);
    rt.commissioning().disarm(2);
    rt.supervisor().noteLink(1, false, 20);
    s = pure_readiness(rt, 20, 1);
    TEST_ASSERT_TRUE(s.selected_zone.commissioned);
    TEST_ASSERT_FALSE(s.selected_zone.armed);
    TEST_ASSERT_FALSE(s.selected_zone.reachable);
    TEST_ASSERT_TRUE(s.selected_zone.reasons & IRR_CCU_READINESS_ZONE_DISARMED);
    TEST_ASSERT_TRUE(s.selected_zone.reasons & IRR_CCU_READINESS_ZONE_UNREACHABLE);
    rt.watering().inhibitDestination(0);
    s = pure_readiness(rt, 20, 1);
    TEST_ASSERT_TRUE(s.pending_hazards);
    TEST_ASSERT_TRUE(s.selected_zone.reasons & IRR_CCU_READINESS_HAZARD);
    TEST_ASSERT_FALSE(s.reasons & IRR_CCU_READINESS_HAZARD);
    rt.watering().inhibitAllDestinations();
    s = pure_readiness(rt, 20, 1);
    TEST_ASSERT_TRUE(s.reasons & IRR_CCU_READINESS_HAZARD);
}

static void test_readiness_revoked_cold_disabled_and_pending_recovery(void)
{
    CcuRuntime rt; client_fixture(rt, IRR_CONFIG_OFF);
    auto s = pure_readiness(rt, 0, 1);
    TEST_ASSERT_TRUE(s.selected_zone.exists);
    TEST_ASSERT_TRUE(s.selected_zone.commissioned);
    TEST_ASSERT_FALSE(s.selected_zone.enabled);
    TEST_ASSERT_FALSE(s.selected_zone.configured);
    rt.abortAll(0);
    s = pure_readiness(rt, 0, 1);
    TEST_ASSERT_TRUE(s.run_revoked);
    TEST_ASSERT_TRUE(s.control_suspended);
    TEST_ASSERT_TRUE(s.reasons & IRR_CCU_READINESS_REVOKED);
    CcuRuntime cold; recover_client_fixture(cold, 0);
    s = pure_readiness(cold, 0, 1);
    TEST_ASSERT_TRUE(s.store_ready);
    TEST_ASSERT_FALSE(s.run_owned);
    TEST_ASSERT_TRUE(s.control_suspended);
    TEST_ASSERT_FALSE(s.selected_zone.armed);

    CcuRuntime active; client_fixture(active);
    irr_operation_key_t key{}; key.bytes[0] = 42;
    irr_operation_view_t view{}; bool duplicate;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        active.startClientOperation(1, 1, key, 10, view, duplicate));
    s = pure_readiness(active, 10, 1);
    TEST_ASSERT_TRUE(s.busy);
    WateringCoordinator::Feedback fb;
    active.step(20, fb, nullptr, nullptr);
    fb.vc_open_ack = true; active.step(30, fb, nullptr, nullptr);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart,
        (int)active.step(40, fb, nullptr, nullptr).kind);
    CcuRuntime interrupted; recover_client_fixture(interrupted, 0);
    s = pure_readiness(interrupted, 0, 1);
    TEST_ASSERT_TRUE(s.recovery_required);
    TEST_ASSERT_TRUE(s.recovery_commands_pending);
    TEST_ASSERT_TRUE(s.budget_uncertain);
    TEST_ASSERT_TRUE(s.pending_hazards);
}

static void test_readiness_clock_persistence_fence_and_clean_freeze_are_pure(void)
{
    reset_clock_media();
    CcuRuntime rt;
    TEST_ASSERT_TRUE(rt.configureClockStore(&g_clock_media, 0, sizeof(g_clock_bytes)));
    CleanFixture image; image.attach(rt, true);
    TEST_ASSERT_TRUE(pure_readiness(rt, 0, 1).clock_valid);
    g_clock_media.fault.fail_sync = true;
    auto utc = runtime_utc_fixture();
    TEST_ASSERT_FALSE(rt.syncClock(IRR_CLOCK_SRC_RTC, utc, 10, 0, 0));
    TEST_ASSERT_TRUE(irr_clock_valid(&rt.clock(), 10));
    TEST_ASSERT_FALSE(pure_readiness(rt, 10, 1).clock_valid);
    /* Separate healthy owner so clean close can satisfy its clock predicate. */
    CcuRuntime healthy; CleanFixture clean; clean.attach(healthy, true);
    TEST_ASSERT_TRUE(healthy.noteFreshSession(clean_session()));
    TEST_ASSERT_EQUAL_INT((int)CleanResult::Ok, (int)healthy.closeCleanRun(true, 0));
    const unsigned syncs = clean.sync_calls;
    auto s = pure_readiness(healthy, 0, 1);
    TEST_ASSERT_TRUE(s.run_frozen);
    TEST_ASSERT_FALSE(s.run_owned);
    TEST_ASSERT_TRUE(s.control_suspended);
    TEST_ASSERT_FALSE(s.selected_zone.armed);
    TEST_ASSERT_EQUAL_UINT(syncs, clean.sync_calls);
}

static irr_ccu_policy_preview_t pure_preview(const CcuRuntime &rt,uint64_t zone,
    uint64_t revision,irr_time_us now,irr_config_status_t expected=IRR_CONFIG_OK)
{
    uint8_t before[sizeof(rt)]; memcpy(before,&rt,sizeof(rt));
    irr_ccu_policy_preview_t out{};
    TEST_ASSERT_EQUAL_INT(expected,rt.previewZoneConfiguration(zone,revision,now,out));
    TEST_ASSERT_EQUAL_MEMORY(before,&rt,sizeof(rt));
    return out;
}

static void test_owner_preview_claim_clock_offset_and_storage_purity(void)
{
    CcuRuntime rt; configure_operation_store(rt); config_inventory(rt); attach_config(rt);
    auto zone=configured_zone(); uint64_t id,revision;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK,rt.upsertZoneConfiguration(zone,0,id,revision,0));
    arm_config(rt);
    /* Same local 06:00 used by step(), with a nonzero fixed UTC offset. */
    TEST_ASSERT_TRUE(rt.configureClock(3600000000LL,1000000,120));
    auto utc=runtime_utc_fixture(); utc.hour=4; utc.minute=0; utc.second=0;
    TEST_ASSERT_TRUE(rt.syncClock(IRR_CLOCK_SRC_RTC,utc,0,0,0));
    const int64_t first=irr_calendar_to_epoch(&utc);
    uint8_t journal[OP_REGION],config[sizeof(config_bytes)];
    memcpy(journal,g_op_backing,sizeof(journal)); memcpy(config,config_bytes,sizeof(config));
    for(unsigned i=0;i<3;++i) {
        auto out=pure_preview(rt,id,revision,10);
        TEST_ASSERT_TRUE(out.has_occurrence);
        TEST_ASSERT_EQUAL_INT(IRR_CCU_PREVIEW_OCCURRENCE,out.reason);
        TEST_ASSERT_EQUAL_INT64(first,out.occurrence_utc_epoch_s);
        TEST_ASSERT_EQUAL_INT64(first+1800,out.window_close_utc_epoch_s);
    }
    TEST_ASSERT_EQUAL_MEMORY(journal,g_op_backing,sizeof(journal));
    TEST_ASSERT_EQUAL_MEMORY(config,config_bytes,sizeof(config));
    WateringCoordinator::Feedback fb; rt.step(10,fb,nullptr,nullptr);
    TEST_ASSERT_EQUAL_UINT32(1,rt.loop().schedulesClaimed());
    memcpy(journal,g_op_backing,sizeof(journal));
    auto out=pure_preview(rt,id,revision,10);
    TEST_ASSERT_TRUE(out.has_occurrence);
    TEST_ASSERT_EQUAL_INT64(first+86400,out.occurrence_utc_epoch_s);
    TEST_ASSERT_EQUAL_MEMORY(journal,g_op_backing,sizeof(journal));
    TEST_ASSERT_EQUAL_MEMORY(config,config_bytes,sizeof(config));
    pure_preview(rt,id,0,10,IRR_CONFIG_STALE);
    pure_preview(rt,UINT64_MAX,revision,10,IRR_CONFIG_NOT_FOUND);
    pure_preview(rt,0,revision,10,IRR_CONFIG_INVALID);
    out=pure_preview(rt,id,revision,3600000001LL);
    TEST_ASSERT_FALSE(out.has_occurrence); TEST_ASSERT_EQUAL_INT(IRR_CCU_PREVIEW_INVALID_CLOCK,out.reason);
}

static void test_owner_preview_pending_scan_does_not_advance_or_resync(void)
{
    CcuRuntime rt; configure_operation_store(rt); config_inventory(rt); attach_config(rt);
    auto zone=configured_zone(); uint64_t id,revision;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK,rt.upsertZoneConfiguration(zone,0,id,revision,0));
    arm_config(rt);
    auto utc=runtime_utc_fixture(); utc.hour=5; utc.minute=59;
    TEST_ASSERT_TRUE(rt.syncClock(IRR_CLOCK_SRC_RTC,utc,0,0,0));
    WateringCoordinator::Feedback fb; rt.step(0,fb,nullptr,nullptr);
    const int64_t later=irr_calendar_to_epoch(&utc)+
        static_cast<int64_t>(IRR_SCHEDULER_SCAN_DAYS_PER_ADVANCE+10)*86400;
    irr_epoch_to_calendar(later,&utc);
    TEST_ASSERT_TRUE(rt.syncClock(IRR_CLOCK_SRC_RTC,utc,10,0,0));
    rt.step(10,fb,nullptr,nullptr);
    uint8_t journal[OP_REGION]; memcpy(journal,g_op_backing,sizeof(journal));
    for(unsigned i=0;i<3;++i) {
        auto out=pure_preview(rt,id,revision,10);
        TEST_ASSERT_FALSE(out.has_occurrence);
        TEST_ASSERT_EQUAL_INT(IRR_CCU_PREVIEW_PENDING_SCAN,out.reason);
    }
    TEST_ASSERT_EQUAL_MEMORY(journal,g_op_backing,sizeof(journal));
    TEST_ASSERT_EQUAL_UINT32(0,rt.loop().schedulesClaimed());
    rt.step(20,fb,nullptr,nullptr);
    TEST_ASSERT_TRUE(pure_preview(rt,id,revision,20).has_occurrence);
}

static void test_owner_preview_modes_invalid_clock_and_unavailable(void)
{
    CcuRuntime absent;
    pure_preview(absent,1,0,0,IRR_CONFIG_NOT_READY);
    const irr_config_policy_t policies[]={IRR_CONFIG_OFF,IRR_CONFIG_SCHEDULE,IRR_CONFIG_MOISTURE};
    for(auto policy:policies) {
        CcuRuntime rt; config_inventory(rt); attach_config(rt);
        auto zone=configured_zone(policy); uint64_t id,revision;
        TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK,rt.upsertZoneConfiguration(zone,0,id,revision,0));
        const auto reason=policy==IRR_CONFIG_OFF?IRR_CCU_PREVIEW_OFF:
            policy==IRR_CONFIG_MOISTURE?IRR_CCU_PREVIEW_MOISTURE:IRR_CCU_PREVIEW_INVALID_CLOCK;
        auto out=pure_preview(rt,id,revision,0);
        TEST_ASSERT_EQUAL_INT(policy,out.policy); TEST_ASSERT_FALSE(out.has_occurrence);
        TEST_ASSERT_EQUAL_INT(reason,out.reason);
        if(policy==IRR_CONFIG_SCHEDULE) {
            TEST_ASSERT_TRUE(rt.configureClock(1000,1000,-120));
            auto utc=runtime_utc_fixture(); utc.hour=8; utc.minute=0; utc.second=0;
            TEST_ASSERT_TRUE(rt.syncClock(IRR_CLOCK_SRC_MANUAL,utc,0,0,0));
            out=pure_preview(rt,id,revision,0);
            TEST_ASSERT_EQUAL_INT64(irr_calendar_to_epoch(&utc),out.occurrence_utc_epoch_s);
            TEST_ASSERT_TRUE(out.has_occurrence);
            TEST_ASSERT_EQUAL_INT(IRR_CCU_PREVIEW_INVALID_CLOCK,pure_preview(rt,id,revision,-1).reason);
            TEST_ASSERT_EQUAL_INT(IRR_CCU_PREVIEW_INVALID_CLOCK,pure_preview(rt,id,revision,IRR_TIME_NEVER).reason);
            utc.year=1969;
            TEST_ASSERT_TRUE(rt.syncClock(IRR_CLOCK_SRC_MANUAL,utc,0,0,0));
            out=pure_preview(rt,id,revision,0);
            TEST_ASSERT_FALSE(out.has_occurrence);
            TEST_ASSERT_EQUAL_INT(IRR_CCU_PREVIEW_NO_OCCURRENCE,out.reason);
        }
        config_media.fault.fail_sync=true;
        zone.id=id; zone.dose_ul=60000;
        if(policy==IRR_CONFIG_OFF) zone.policy=IRR_CONFIG_SCHEDULE;
        TEST_ASSERT_EQUAL_INT(IRR_CONFIG_IO,rt.upsertZoneConfiguration(zone,revision,id,revision,0));
        pure_preview(rt,1,1,0,IRR_CONFIG_NOT_READY);
    }
    reset_clock_media();
    CcuRuntime fenced;
    TEST_ASSERT_TRUE(fenced.configureClockStore(&g_clock_media,0,sizeof(g_clock_bytes)));
    config_inventory(fenced); attach_config(fenced);
    auto zone=configured_zone(); uint64_t id,revision;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK,fenced.upsertZoneConfiguration(zone,0,id,revision,0));
    arm_config(fenced);
    g_clock_media.fault.fail_sync=true;
    auto utc=runtime_utc_fixture();
    TEST_ASSERT_FALSE(fenced.syncClock(IRR_CLOCK_SRC_RTC,utc,10,0,0));
    uint8_t clock_before[sizeof(g_clock_bytes)]; memcpy(clock_before,g_clock_bytes,sizeof(clock_before));
    TEST_ASSERT_EQUAL_INT(IRR_CCU_PREVIEW_INVALID_CLOCK,pure_preview(fenced,id,revision,10).reason);
    TEST_ASSERT_EQUAL_MEMORY(clock_before,g_clock_bytes,sizeof(clock_before));
}

static void test_client_manual_queue_capacity_retry_and_middle_cancellation(void)
{
    CcuRuntime rt; client_fixture(rt);
    irr_operation_key_t key{}; key.bytes[0] = 170;
    irr_operation_view_t view{}; bool duplicate;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, rt.startClientOperation(1, 1, key, 10, view, duplicate));
    const auto active = view.id;
    WateringCoordinator::Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)rt.step(20, fb, nullptr, nullptr).kind);
    irr_operation_id_t waiting[3]{};
    for (unsigned i = 0; i < 3; ++i) {
        key.bytes[0] = static_cast<uint8_t>(171 + i);
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, rt.startClientOperation(1, 1, key, 30 + i, view, duplicate));
        TEST_ASSERT_FALSE(duplicate); TEST_ASSERT_EQUAL_INT(IRR_OP_PHASE_QUEUED, view.phase);
        waiting[i] = view.id;
        TEST_ASSERT_EQUAL_UINT64(active, rt.watering().current().operation_id);
    }
    irr_ccu_readiness_t readiness{};
    const auto head = rt.operationStore().journal.head;
    TEST_ASSERT_TRUE(rt.readinessSnapshot(1, 40, readiness));
    TEST_ASSERT_TRUE(readiness.busy); TEST_ASSERT_FALSE(readiness.global_ready);
    TEST_ASSERT_FALSE(readiness.queue_has_capacity);
    TEST_ASSERT_EQUAL_UINT32(3, readiness.queued_count); TEST_ASSERT_EQUAL_UINT32(4, readiness.admitted_count);
    TEST_ASSERT_EQUAL_UINT32(4, readiness.queue_capacity); TEST_ASSERT_EQUAL_UINT32(4, readiness.admission_capacity);
    TEST_ASSERT_EQUAL_UINT32(head, rt.operationStore().journal.head);
    key.bytes[0] = 174;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_QUEUE_FULL, rt.startClientOperation(1, 1, key, 41, view, duplicate));
    TEST_ASSERT_FALSE(duplicate); TEST_ASSERT_EQUAL_UINT32(head, rt.operationStore().journal.head);
    key.bytes[0] = 171;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, rt.startClientOperation(1, 1, key, 42, view, duplicate));
    TEST_ASSERT_TRUE(duplicate); TEST_ASSERT_EQUAL_UINT64(waiting[0], view.id);
    TEST_ASSERT_EQUAL_UINT32(head, rt.operationStore().journal.head);
    TEST_ASSERT_EQUAL_INT((int)CcuRuntime::StopOperationResult::QueuedCancelled, (int)rt.stopOperation(waiting[1], 43));
    TEST_ASSERT_EQUAL_UINT64(active, rt.watering().current().operation_id);
    TEST_ASSERT_EQUAL_UINT32(2, rt.watering().pendingCount());
    key.bytes[0] = 174;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, rt.startClientOperation(1, 1, key, 44, view, duplicate));
    TEST_ASSERT_FALSE(duplicate); TEST_ASSERT_TRUE(view.id > waiting[2]);
    TEST_ASSERT_TRUE(rt.readinessSnapshot(1, 45, readiness));
    TEST_ASSERT_FALSE(readiness.queue_has_capacity); TEST_ASSERT_EQUAL_UINT32(4, readiness.admitted_count);
}

static void test_client_waiting_admission_preserves_budget_revision_and_arm_gates(void)
{
    CcuRuntime rt; budget_client_fixture(rt, small_budget_profile(), 450000, true);
    irr_operation_key_t key{}; key.bytes[0] = 175;
    irr_operation_view_t view{}; bool duplicate;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, rt.startClientOperation(1, 2, key, 10, view, duplicate));
    const auto active = view.id;
    WateringCoordinator::Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)rt.step(20, fb, nullptr, nullptr).kind);
    const auto head = rt.operationStore().journal.head;
    key.bytes[0] = 176;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_CONFLICT, rt.startClientOperation(2, 1, key, 21, view, duplicate));
    TEST_ASSERT_TRUE(rt.commissioning().disarm(4));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_SUSPENDED, rt.startClientOperation(2, 2, key, 22, view, duplicate));
    TEST_ASSERT_TRUE(rt.commissioning().arm(4));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_BUDGET_WATER, rt.startClientOperation(2, 2, key, 23, view, duplicate));
    TEST_ASSERT_EQUAL_UINT32(head, rt.operationStore().journal.head);
    TEST_ASSERT_EQUAL_UINT64(active, rt.watering().current().operation_id);
    TEST_ASSERT_FALSE(rt.watering().hasQueuedWork());
    irr_moisture_t state{}; TEST_ASSERT_TRUE(rt.loop().moistureState(1, state));
    TEST_ASSERT_EQUAL_UINT64(0, state.reserved_ul); TEST_ASSERT_EQUAL_UINT32(0, state.campaign_doses);
}

static void test_client_queue_cannot_replace_moisture_pending_or_escape_failed_admit(void)
{
    for (unsigned moisture = 0; moisture < 2; ++moisture) {
        CcuRuntime rt; client_fixture(rt, moisture ? IRR_CONFIG_MOISTURE : IRR_CONFIG_SCHEDULE);
        irr_operation_key_t key{}; key.bytes[0] = 177;
        irr_operation_view_t view{}; bool duplicate;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, rt.startClientOperation(1, 1, key, 10, view, duplicate));
        const auto active = view.id;
        WateringCoordinator::Feedback fb; rt.step(20, fb, nullptr, nullptr);
        const auto head = rt.operationStore().journal.head;
        key.bytes[0] = 178;
        if (!moisture) g_op_media.fault.fail_sync = true;
        TEST_ASSERT_NOT_EQUAL(IRR_OPERATION_STORE_OK, rt.startClientOperation(1, 1, key, 30, view, duplicate));
        TEST_ASSERT_FALSE(rt.watering().hasQueuedWork());
        TEST_ASSERT_EQUAL_UINT64(active, rt.watering().current().operation_id);
        if (moisture) {
            TEST_ASSERT_EQUAL_UINT32(head, rt.operationStore().journal.head);
            irr_moisture_t state{}; TEST_ASSERT_TRUE(rt.loop().moistureState(0, state));
            TEST_ASSERT_EQUAL_UINT64(200000, state.reserved_ul); TEST_ASSERT_EQUAL_UINT32(1, state.campaign_doses);
        } else {
            const auto cmd = rt.step(40, fb, nullptr, nullptr);
            TEST_ASSERT_NOT_EQUAL((int)WcCmdKind::PcStart, (int)cmd.kind);
            TEST_ASSERT_NOT_EQUAL((int)WcCmdKind::VcOpen, (int)cmd.kind);
            irr_fault_reset(&g_op_media.fault);
        }
    }
}

static void test_queue_snapshot_original_timing_boundaries_and_nonmutation(void)
{
    CcuRuntime rt;
    rt.noteReset(77, IRR_CLOCK_RST_POWER_ON);
    configure_operation_store(rt); commission_runtime(rt);
    const auto active = start_delivery(rt);
    TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 7000, 60000000, 30000000, 2000));
    unsigned char before[sizeof(rt)], media[sizeof(g_op_media)], bytes[OP_REGION];
    memcpy(before, &rt, sizeof(rt)); memcpy(media, &g_op_media, sizeof(g_op_media));
    memcpy(bytes, g_op_backing, sizeof(bytes));
    irr_ccu_queue_snapshot_t q{};
    TEST_ASSERT_TRUE(rt.queueSnapshot(60000000, q));
    TEST_ASSERT_EQUAL_UINT64(active, q.active.id);
    TEST_ASSERT_EQUAL_UINT32(1, q.waiting_count);
    TEST_ASSERT_EQUAL_UINT32(2, q.durable_live_count);
    TEST_ASSERT_EQUAL_UINT64(active + 1, q.waiting[0].id);
    TEST_ASSERT_EQUAL_UINT32(1, q.waiting[0].position);
    TEST_ASSERT_EQUAL_INT64(60000000, q.waiting[0].deadline_us);
    TEST_ASSERT_TRUE(q.waiting[0].deadline_reached);
    TEST_ASSERT_EQUAL_INT64(0, q.waiting[0].remaining_at_observation_us);
    TEST_ASSERT_EQUAL_INT64(IRR_TIME_NEVER, q.waiting[0].not_before_us);
    TEST_ASSERT_EQUAL_INT64(0, q.waiting[0].civil_open_epoch_s);
    TEST_ASSERT_EQUAL_INT64(0, q.waiting[0].civil_close_epoch_s);
    TEST_ASSERT_FALSE(q.clock_valid); /* No fabricated UTC or civil comparison. */
    TEST_ASSERT_EQUAL_UINT32(77, q.boot_id);
    TEST_ASSERT_TRUE(rt.queueSnapshot(0, q));
    TEST_ASSERT_EQUAL_INT64(60000000, q.waiting[0].remaining_at_observation_us);
    TEST_ASSERT_TRUE(rt.queueSnapshot(IRR_TIME_NEVER - 1, q));
    TEST_ASSERT_TRUE(q.waiting[0].deadline_reached);
    TEST_ASSERT_TRUE(rt.queueSnapshot(-1, q));
    TEST_ASSERT_FALSE(q.waiting[0].deadline_observation_valid);
    TEST_ASSERT_TRUE(rt.queueSnapshot(IRR_TIME_NEVER, q));
    TEST_ASSERT_FALSE(q.monotonic_valid);
    TEST_ASSERT_EQUAL_UINT32(77, q.boot_id);
    TEST_ASSERT_EQUAL_UINT64(rt.clock().generation, q.clock_generation);
    TEST_ASSERT_EQUAL_MEMORY(before, &rt, sizeof(rt));
    TEST_ASSERT_EQUAL_MEMORY(media, &g_op_media, sizeof(g_op_media));
    TEST_ASSERT_EQUAL_MEMORY(bytes, g_op_backing, sizeof(bytes));
}

static void test_queue_cancel_authority_membership_commit_and_single_credit(void)
{
    CcuRuntime rt; configure_operation_store(rt); commission_runtime(rt);
    const auto active = start_delivery(rt);
    TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 7000, 60000000, 30000000, 2000));
    TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 8000, 60000000, 30000000, 2000));
    irr_ccu_queue_snapshot_t q{}; TEST_ASSERT_TRUE(rt.queueSnapshot(2000, q));
    const auto id = q.waiting[0].id;
    uint8_t wrong[16]; memcpy(wrong, q.authority, 16); wrong[0] ^= 1;
    unsigned char before[sizeof(rt)]; memcpy(before, &rt, sizeof(rt));
    TEST_ASSERT_EQUAL_INT(IRR_CCU_CANCEL_QUEUED_OWNER_CHANGED, rt.cancelQueuedOperation(wrong, id, 3000));
    TEST_ASSERT_EQUAL_MEMORY(before, &rt, sizeof(rt));
    const auto store_before = rt.operationStore();
    const auto ledger_before = rt.operationStore().budget->ledger;
    unsigned char watering_before[sizeof(rt.watering())];
    memcpy(watering_before, &rt.watering(), sizeof(rt.watering()));
    TEST_ASSERT_EQUAL_INT(IRR_CCU_CANCEL_QUEUED_NOT_QUEUED, rt.cancelQueuedOperation(q.authority, active, 3000));
    TEST_ASSERT_EQUAL_INT(IRR_CCU_CANCEL_QUEUED_NOT_QUEUED, rt.cancelQueuedOperation(q.authority, 900, 3000));
    TEST_ASSERT_EQUAL_MEMORY(&store_before, &rt.operationStore(), sizeof(store_before));
    TEST_ASSERT_EQUAL_MEMORY(&ledger_before, &rt.operationStore().budget->ledger, sizeof(ledger_before));
    TEST_ASSERT_EQUAL_MEMORY(watering_before, &rt.watering(), sizeof(rt.watering()));
    irr_budget_t budget{}; TEST_ASSERT_TRUE(rt.budgetSnapshot(budget));
    const auto spendable = irr_budget_spendable(&budget);
    irr_operation_store_entry_t old{};
    TEST_ASSERT_TRUE(irr_operation_store_get(&rt.operationStore(), id + 1, &old));
    TEST_ASSERT_EQUAL_INT(IRR_CCU_CANCEL_QUEUED_COMMITTED, rt.cancelQueuedOperation(q.authority, id, 3000));
    TEST_ASSERT_TRUE(rt.budgetSnapshot(budget));
    TEST_ASSERT_EQUAL_UINT64(spendable + 7000, irr_budget_spendable(&budget));
    TEST_ASSERT_EQUAL_UINT64(0, budget.lifetime_consumed_ul);
    TEST_ASSERT_TRUE(rt.queueSnapshot(3000, q));
    TEST_ASSERT_EQUAL_UINT64(id + 1, q.waiting[0].id);
    TEST_ASSERT_EQUAL_UINT32(1, q.waiting[0].position);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Delivering, (int)rt.watering().phase());
    irr_operation_store_entry_t after{};
    TEST_ASSERT_TRUE(irr_operation_store_get(&rt.operationStore(), id + 1, &after));
    TEST_ASSERT_EQUAL_UINT32(old.view.queue_position, after.view.queue_position);
    const auto count = rt.operationStore().journal.count;
    TEST_ASSERT_EQUAL_INT(IRR_CCU_CANCEL_QUEUED_NOT_QUEUED, rt.cancelQueuedOperation(q.authority, id, 4000));
    TEST_ASSERT_TRUE(rt.budgetSnapshot(budget));
    TEST_ASSERT_EQUAL_UINT64(spendable + 7000, irr_budget_spendable(&budget));
    TEST_ASSERT_EQUAL_UINT32(count, rt.operationStore().journal.count);
}

static void test_queue_cancel_queued_to_active_race_never_stops(void)
{
    CcuRuntime rt; configure_operation_store(rt); commission_runtime(rt);
    TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 5000, 60000000, 30000000, 0));
    irr_ccu_queue_snapshot_t q{}; TEST_ASSERT_TRUE(rt.queueSnapshot(0, q));
    const auto id = q.waiting[0].id;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)rt.step(0, {}, nullptr, nullptr).kind);
    const auto count = rt.operationStore().journal.count;
    TEST_ASSERT_EQUAL_INT(IRR_CCU_CANCEL_QUEUED_NOT_QUEUED, rt.cancelQueuedOperation(q.authority, id, 1));
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::AwaitVcAck, (int)rt.watering().phase());
    TEST_ASSERT_EQUAL_UINT32(count, rt.operationStore().journal.count);
}

static void test_queue_original_civil_bounds_and_safe_large_remaining(void)
{
    CcuRuntime rt; configure_operation_store(rt); commission_runtime(rt);
    TEST_ASSERT_TRUE(rt.configureClock(100000000, 1000000, 120));
    DeliveryRequest r{};
    r.destination = 0; r.pc_serial = 2; r.vc_serial = 1; r.volume_ul = 5000;
    r.pc_permit_us = 3000000; r.deadline = IRR_TIME_NEVER - 10000000;
    r.window_start_us = 0; r.window_close_us = IRR_TIME_NEVER - 1;
    r.civil_open_epoch_s = 123456; r.civil_close_epoch_s = 234567;
    TEST_ASSERT_TRUE(rt.watering().enqueue(r, 0));
    irr_ccu_queue_snapshot_t q{};
    TEST_ASSERT_TRUE(rt.queueSnapshot(0, q));
    TEST_ASSERT_EQUAL_INT64(IRR_TIME_NEVER - 10000000, q.waiting[0].remaining_at_observation_us);
    TEST_ASSERT_EQUAL_INT64(0, q.waiting[0].not_before_us);
    TEST_ASSERT_EQUAL_INT64(123456, q.waiting[0].civil_open_epoch_s);
    TEST_ASSERT_EQUAL_INT64(234567, q.waiting[0].civil_close_epoch_s);
    TEST_ASSERT_EQUAL_INT(120, q.fixed_offset_min);
    TEST_ASSERT_FALSE(q.clock_valid);
}

static void test_queue_cancel_validates_actual_media_authority_and_read_failure(void)
{
    CcuRuntime rt; configure_operation_store(rt); commission_runtime(rt);
    TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 5000, 60000000, 30000000, 0));
    irr_ccu_queue_snapshot_t q{}; TEST_ASSERT_TRUE(rt.queueSnapshot(0, q));
    const auto before = rt.operationStore();
    const auto ledger_before = rt.operationStore().budget->ledger;
    g_op_media.fault.fail_read_off = 0;
    TEST_ASSERT_EQUAL_INT(IRR_CCU_CANCEL_QUEUED_UNAVAILABLE,
        rt.cancelQueuedOperation(q.authority, q.waiting[0].id, 1));
    TEST_ASSERT_EQUAL_MEMORY(&before, &rt.operationStore(), sizeof(before));
    TEST_ASSERT_EQUAL_MEMORY(&ledger_before, &rt.operationStore().budget->ledger, sizeof(ledger_before));
    irr_fault_reset(&g_op_media.fault);
    auto foreign = g_storage_identity; foreign.bytes[0] ^= 1;
    memset(g_op_backing, 0xff, sizeof(g_op_backing));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_provision_empty(&g_op_media, 0, OP_REGION, &foreign));
    TEST_ASSERT_EQUAL_INT(IRR_CCU_CANCEL_QUEUED_OWNER_CHANGED,
        rt.cancelQueuedOperation(q.authority, q.waiting[0].id, 1));
    TEST_ASSERT_EQUAL_MEMORY(&before, &rt.operationStore(), sizeof(before));
    TEST_ASSERT_EQUAL_MEMORY(&ledger_before, &rt.operationStore().budget->ledger, sizeof(ledger_before));
}

static void test_queue_reset_never_compares_original_deadline_in_new_boot_domain(void)
{
    CcuRuntime rt; rt.noteReset(77, IRR_CLOCK_RST_POWER_ON);
    configure_operation_store(rt); commission_runtime(rt);
    TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 5000, 60000000, 30000000, 0));
    irr_ccu_queue_snapshot_t before{}, after{};
    TEST_ASSERT_TRUE(rt.queueSnapshot(1, before));
    TEST_ASSERT_TRUE(before.monotonic_valid);
    rt.noteReset(78, IRR_CLOCK_RST_BROWNOUT);
    TEST_ASSERT_TRUE(rt.queueSnapshot(0, after));
    TEST_ASSERT_EQUAL_UINT32(78, after.boot_id);
    TEST_ASSERT_FALSE(after.monotonic_valid);
    TEST_ASSERT_FALSE(after.waiting[0].deadline_observation_valid);
    TEST_ASSERT_EQUAL_INT64(before.waiting[0].deadline_us, after.waiting[0].deadline_us);
    TEST_ASSERT_EQUAL_UINT64(before.waiting[0].id, after.waiting[0].id);
    TEST_ASSERT_TRUE(after.run_revoked);
}

static void test_queue_cancel_rejects_same_authority_same_head_changed_ledger_image(void)
{
    CcuRuntime rt; configure_operation_store(rt); commission_runtime(rt);
    TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 5000, 60000000, 30000000, 0));
    irr_ccu_queue_snapshot_t q{}; TEST_ASSERT_TRUE(rt.queueSnapshot(0, q));
    const auto head = rt.operationStore().journal.head;
    const auto ledger = rt.operationStore().budget->ledger;
    /* A different valid image with the same authority, layout, run, ID and
     * queued request is still not the image behind this owner's live ledger. */
    CcuRuntime other; reset_operation_media();
    TEST_ASSERT_TRUE(other.configureStorageIdentity(g_storage_identity));
    TEST_ASSERT_TRUE(other.configureCommonMeter(true));
    TEST_ASSERT_TRUE(other.configureBudgetProfile(irr_test_budget_profile(), true));
    TEST_ASSERT_TRUE(other.configureOperationStore(&g_op_media, 0, OP_REGION, 0));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        other.reconcileBudgetInventory(IRR_TEST_BUDGET_INVENTORY_UL - 1000, 0, true));
    TEST_ASSERT_TRUE(other.beginControlRun(0)); commission_runtime(other);
    TEST_ASSERT_TRUE(other.loop().manualDeliver(0, 1, 2, 0, 5000, 60000000, 30000000, 0));
    TEST_ASSERT_EQUAL_UINT32(head, other.operationStore().journal.head);
    unsigned char bytes[OP_REGION]; memcpy(bytes, g_op_backing, sizeof(bytes));
    TEST_ASSERT_EQUAL_INT(IRR_CCU_CANCEL_QUEUED_OWNER_CHANGED,
        rt.cancelQueuedOperation(q.authority, q.waiting[0].id, 1));
    TEST_ASSERT_EQUAL_UINT32(1, rt.watering().pendingCount());
    TEST_ASSERT_EQUAL_MEMORY(&ledger, &rt.operationStore().budget->ledger, sizeof(ledger));
    TEST_ASSERT_EQUAL_MEMORY(bytes, g_op_backing, sizeof(bytes));
}

struct QueueCommitFault { unsigned mode; bool wrote; };
static int queue_fault_read(void *ctx, uint32_t off, uint8_t *dst, uint32_t n)
{
    auto &s = *static_cast<QueueCommitFault *>(ctx);
    if (s.wrote && s.mode == 2) return IRR_MEDIA_ERR_FAULT;
    memcpy(dst, g_op_backing + off, n); return IRR_MEDIA_OK;
}
static int queue_fault_write(void *ctx, uint32_t off, const uint8_t *src, uint32_t n)
{
    auto &s = *static_cast<QueueCommitFault *>(ctx); s.wrote = true;
    if (s.mode == 0) return IRR_MEDIA_ERR_FAULT;
    memcpy(g_op_backing + off, src, n); return IRR_MEDIA_OK;
}
static int queue_fault_erase(void *, uint32_t off, uint32_t n)
{ memset(g_op_backing + off, 0xff, n); return IRR_MEDIA_OK; }
static int queue_fault_sync(void *ctx)
{
    auto &s = *static_cast<QueueCommitFault *>(ctx);
    return s.wrote && s.mode == 1 ? IRR_MEDIA_ERR_FAULT : IRR_MEDIA_OK;
}
static void test_queue_cancel_write_sync_readback_ambiguity_fences_without_credit(void)
{
    const irr_media_ops_t ops = {queue_fault_read, queue_fault_write, queue_fault_erase, queue_fault_sync};
    for (unsigned mode = 0; mode < 3; ++mode) {
        CcuRuntime rt; configure_operation_store(rt); commission_runtime(rt);
        const auto active = start_delivery(rt);
        TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 7000, 60000000, 30000000, 2000));
        irr_ccu_queue_snapshot_t q{}; TEST_ASSERT_TRUE(rt.queueSnapshot(2000, q));
        const auto available = rt.operationStore().budget->ledger.available_ul;
        QueueCommitFault fault{mode, false};
        g_op_media.ops = &ops; g_op_media.ctx = &fault;
        TEST_ASSERT_EQUAL_INT(IRR_CCU_CANCEL_QUEUED_COMMIT_UNKNOWN,
            rt.cancelQueuedOperation(q.authority, active + 1, 3000));
        TEST_ASSERT_TRUE(fault.wrote);
        TEST_ASSERT_FALSE(rt.operationStoreReady());
        TEST_ASSERT_TRUE(rt.watering().storeFenced());
        TEST_ASSERT_EQUAL_UINT64(available, rt.operationStore().budget->ledger.available_ul);
        TEST_ASSERT_EQUAL_UINT64(active, rt.watering().current().operation_id);
        TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Delivering, (int)rt.watering().phase());
        TEST_ASSERT_EQUAL_INT(IRR_CCU_CANCEL_QUEUED_UNAVAILABLE,
            rt.cancelQueuedOperation(q.authority, active + 1, 4000));
        TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop, (int)rt.step(4000, {}, nullptr, nullptr).kind);
        g_op_media.ops = nullptr; g_op_media.ctx = nullptr;
    }
}

/* Explicit synthetic enrollment before runtime ownership, never startup inference. */
static void enroll_fixture_lines(irr_media_t &media)
{
    irr_line_store_t store;
    irr_line_store_init(&store, &media, 0, media.size);
    TEST_ASSERT_TRUE(irr_line_store_recover(&store));
    const uint32_t serials[IRR_LINE_STORE_MAX_PCS] = {2, 0, 0, 0};
    TEST_ASSERT_TRUE(irr_line_store_reconcile(&store, serials));
}

static void test_off_blocks_automatic_admission_without_policy_debit(void)
{
    for (unsigned moisture = 0; moisture < 2; ++moisture) {
        for (unsigned line_off = 0; line_off < 2; ++line_off) {
            uint8_t bytes[512]; memset(bytes, 0xff, sizeof(bytes));
            irr_media_t media;
            irr_media_init(&media, IRR_MEDIA_FRAM, bytes, sizeof(bytes), 1);
            CcuRuntime rt;
            configure_operation_store(rt); config_inventory(rt); attach_config(rt);
            enroll_fixture_lines(media);
            TEST_ASSERT_TRUE(rt.configureLineStore(&media, 0, sizeof(bytes)));
            TEST_ASSERT_TRUE(rt.enableLine(2, 0));
            auto z = configured_zone(moisture ? IRR_CONFIG_MOISTURE : IRR_CONFIG_SCHEDULE);
            z.enabled = line_off ? 1 : 0;
            uint64_t id = 0, rev = 0;
            TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(z, 0, id, rev, 0));
            arm_config(rt);
            if (line_off) TEST_ASSERT_TRUE(rt.disableLine(2, 0, 0));
            const auto head = rt.operationStore().journal.head;
            for (irr_time_us now = 10000; now <= 14000; now += 2000)
                TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None,
                    (int)rt.step(now, {}, bound_config_sample, nullptr).kind);
            TEST_ASSERT_EQUAL_UINT32(0, rt.loop().schedulesClaimed());
            TEST_ASSERT_EQUAL_UINT32(0, rt.loop().dosesReleased());
            TEST_ASSERT_FALSE(rt.watering().active());
            TEST_ASSERT_FALSE(rt.watering().hasQueuedWork());
            TEST_ASSERT_EQUAL_UINT32(head, rt.operationStore().journal.head);
            /* The coordinator's public admission port must not bypass OFF. */
            TEST_ASSERT_FALSE(rt.loop().manualDeliver(0, 1, 2, 0, 5000,
                30000000, 10000000, 15000));
            if (moisture) {
                irr_moisture_t state{};
                TEST_ASSERT_TRUE(rt.loop().moistureState(0, state));
                TEST_ASSERT_EQUAL_UINT64(0, state.reserved_ul);
                TEST_ASSERT_EQUAL_UINT64(0, state.campaign_ul);
                TEST_ASSERT_EQUAL_UINT32(0, state.doses_reserved);
            }
            /* Re-enable must restore eligibility without replacing the policy. */
            if (line_off) TEST_ASSERT_TRUE(rt.enableLine(2, 0));
            else {
                z.id = id; z.enabled = 1;
                TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK,
                    rt.upsertZoneConfiguration(z, rev, id, rev, 16000));
                rt.commissioning().arm(1); rt.commissioning().arm(2);
            }
            rt.step(20000, {}, bound_config_sample, nullptr);
            rt.step(22000, {}, bound_config_sample, nullptr);
            TEST_ASSERT_EQUAL_UINT32(moisture ? 0 : 1, rt.loop().schedulesClaimed());
            TEST_ASSERT_EQUAL_UINT32(moisture ? 1 : 0, rt.loop().dosesReleased());
        }
    }
}

static void test_disable_line_cancels_adjacent_entries_and_preserves_other_line(void)
{
    uint8_t bytes[512]; memset(bytes, 0xff, sizeof(bytes));
    irr_media_t media;
    irr_media_init(&media, IRR_MEDIA_FRAM, bytes, sizeof(bytes), 1);
    CcuRuntime rt;
    configure_operation_store(rt); config_inventory(rt, true); attach_config(rt);
    enroll_fixture_lines(media);
    TEST_ASSERT_TRUE(rt.configureLineStore(&media, 0, sizeof(bytes)));
    TEST_ASSERT_TRUE(rt.enableLine(2, 0)); TEST_ASSERT_TRUE(rt.enableLine(2, 1));
    auto z = configured_zone(); uint64_t id = 0, rev = 0;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(z, 0, id, rev, 0));
    z.vc_serial = 4; z.outlet = 1; z.soil_serial = 4;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(z, rev, id, rev, 0));
    arm_config(rt); rt.commissioning().arm(4); rt.supervisor().noteLink(4, true, 0);
    rt.loop().setAutomaticAdmissionEnabled(false);
    TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 5000, 30000000, 10000000, 0));
    rt.step(1, {}, nullptr, nullptr);
    const auto active = rt.watering().current().operation_id;
    TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 5000, 30000000, 10000000, 2));
    const auto first = rt.watering().waitingAt(0)->operation_id;
    TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 5000, 30000000, 10000000, 2));
    const auto second = rt.watering().waitingAt(1)->operation_id;
    TEST_ASSERT_TRUE(rt.loop().manualDeliver(1, 4, 2, 1, 5000, 30000000, 10000000, 2));
    const auto other = rt.watering().waitingAt(2)->operation_id;
    TEST_ASSERT_TRUE(rt.disableLine(2, 0, 3));
    TEST_ASSERT_EQUAL_UINT64(active, rt.watering().current().operation_id);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Aborting, (int)rt.watering().phase());
    TEST_ASSERT_EQUAL_UINT32(1, rt.watering().pendingCount());
    TEST_ASSERT_EQUAL_UINT64(other, rt.watering().waitingAt(0)->operation_id);
    const irr_operation_id_t cancelled_ids[] = {first, second};
    for (auto cancelled : cancelled_ids) {
        irr_operation_view_t view{};
        TEST_ASSERT_TRUE(rt.operationView(cancelled, view));
        TEST_ASSERT_EQUAL_INT(IRR_OP_PHASE_TERMINAL, view.phase);
        TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_CANCELLED, view.outcome);
    }
    TEST_ASSERT_TRUE(rt.disableLine(2, 0, 4));
    TEST_ASSERT_EQUAL_UINT64(other, rt.watering().waitingAt(0)->operation_id);
}

static void test_unready_line_store_blocks_automatic_admission(void)
{
    for (unsigned moisture = 0; moisture < 2; ++moisture) {
        uint8_t bytes[512]; memset(bytes, 0xff, sizeof(bytes));
        irr_media_t media;
        irr_media_init(&media, IRR_MEDIA_FRAM, bytes, sizeof(bytes), 1);
        CcuRuntime rt;
        configure_operation_store(rt); config_inventory(rt); attach_config(rt);
        enroll_fixture_lines(media);
        TEST_ASSERT_TRUE(rt.configureLineStore(&media, 0, sizeof(bytes)));
        TEST_ASSERT_TRUE(rt.enableLine(2, 0));
        auto z = configured_zone(moisture ? IRR_CONFIG_MOISTURE : IRR_CONFIG_SCHEDULE);
        uint64_t id = 0, rev = 0;
        TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(z, 0, id, rev, 0));
        arm_config(rt);
        media.fault.fail_sync = true;
        TEST_ASSERT_FALSE(rt.disableLine(2, 0, 0));
        rt.step(10000, {}, bound_config_sample, nullptr);
        rt.step(12000, {}, bound_config_sample, nullptr);
        TEST_ASSERT_EQUAL_UINT32(0, rt.loop().schedulesClaimed());
        TEST_ASSERT_EQUAL_UINT32(0, rt.loop().dosesReleased());
        TEST_ASSERT_FALSE(rt.watering().active());
        TEST_ASSERT_FALSE(rt.watering().hasQueuedWork());
    }
}

static void test_unmanaged_manual_obeys_attached_line_off(void)
{
    uint8_t bytes[512]; memset(bytes, 0xff, sizeof(bytes));
    irr_media_t media;
    irr_media_init(&media, IRR_MEDIA_FRAM, bytes, sizeof(bytes), 1);
    CcuRuntime rt;
    configure_operation_store(rt);
    rt.recordBootCheck(1, true, 0);
    rt.recordBootCheck(2, true, 0);
    rt.recordBootCheck(3, true, 0);
    TEST_ASSERT_TRUE(rt.commissioning().addDevice(1, DeviceRole::Vc, 1));
    TEST_ASSERT_TRUE(rt.commissioning().addDevice(2, DeviceRole::Pc, 2));
    TEST_ASSERT_TRUE(rt.commissioning().bindDestination(1, 1));
    TEST_ASSERT_TRUE(rt.commissioning().bindZone(42u, 1, 2, 1, 0));
    TEST_ASSERT_TRUE(rt.commissioning().arm(1));
    TEST_ASSERT_TRUE(rt.commissioning().arm(2));
    rt.supervisor().noteLink(1, true, 0);
    rt.supervisor().noteLink(2, true, 0);
    enroll_fixture_lines(media);
    TEST_ASSERT_TRUE(rt.configureLineStore(&media, 0, sizeof(bytes)));
    TEST_ASSERT_TRUE(rt.enableLine(2, 0));
    TEST_ASSERT_TRUE(rt.disableLine(2, 0, 0));
    /* No policy entry exists in unmanaged mode; the attached store must still
     * authorize the request's actual physical line. */
    TEST_ASSERT_FALSE(rt.loop().manualDeliver(1, 1, 2, 0, 5000,
        60000000, 30000000, 0));
    TEST_ASSERT_FALSE(rt.watering().hasQueuedWork());
    TEST_ASSERT_TRUE(rt.enableLine(2, 0));
    TEST_ASSERT_TRUE(rt.loop().manualDeliver(1, 1, 2, 0, 5000,
        60000000, 30000000, 0));
}

static void test_line_store_attachment_rejected_during_admitted_work(void)
{
    CcuRuntime rt;
    configure_operation_store(rt);
    rt.recordBootCheck(1, true, 0);
    rt.recordBootCheck(2, true, 0);
    rt.recordBootCheck(3, true, 0);
    TEST_ASSERT_TRUE(rt.commissioning().addDevice(1, DeviceRole::Vc, 1));
    TEST_ASSERT_TRUE(rt.commissioning().addDevice(2, DeviceRole::Pc, 2));
    TEST_ASSERT_TRUE(rt.commissioning().bindDestination(1, 1));
    TEST_ASSERT_TRUE(rt.commissioning().bindZone(42u, 1, 2, 1, 0));
    TEST_ASSERT_TRUE(rt.commissioning().arm(1));
    TEST_ASSERT_TRUE(rt.commissioning().arm(2));
    rt.supervisor().noteLink(1, true, 0);
    rt.supervisor().noteLink(2, true, 0);
    TEST_ASSERT_TRUE(rt.loop().manualDeliver(1, 1, 2, 0, 5000,
        60000000, 30000000, 0));
    TEST_ASSERT_TRUE(rt.watering().hasQueuedWork());
    uint8_t bytes[512]; memset(bytes, 0xff, sizeof(bytes));
    irr_media_t media;
    irr_media_init(&media, IRR_MEDIA_FRAM, bytes, sizeof(bytes), 1);
    enroll_fixture_lines(media);
    /* Queued work was admitted without a store; a late attach must not let it
     * run past an OFF checkpoint. */
    TEST_ASSERT_FALSE(rt.configureLineStore(&media, 0, sizeof(bytes)));
    WateringCoordinator::Feedback fb;
    TEST_ASSERT_EQUAL((int)WcCmdKind::VcOpen, (int)rt.step(1000000, fb, nullptr, nullptr).kind);
    uint8_t active_bytes[512]; memset(active_bytes, 0xff, sizeof(active_bytes));
    irr_media_t active_media;
    irr_media_init(&active_media, IRR_MEDIA_FRAM, active_bytes, sizeof(active_bytes), 1);
    TEST_ASSERT_FALSE(rt.configureLineStore(&active_media, 0, sizeof(active_bytes)));
}

static void test_disable_line_reports_cancellation_commit_failure(void)
{
    const irr_media_ops_t ops = {queue_fault_read, queue_fault_write, queue_fault_erase, queue_fault_sync};
    for (unsigned mode = 0; mode < 3; ++mode) {
        uint8_t bytes[512]; memset(bytes, 0xff, sizeof(bytes));
        irr_media_t media;
        irr_media_init(&media, IRR_MEDIA_FRAM, bytes, sizeof(bytes), 1);
        CcuRuntime rt; client_fixture(rt);
        enroll_fixture_lines(media);
        TEST_ASSERT_TRUE(rt.configureLineStore(&media, 0, sizeof(bytes)));
        TEST_ASSERT_TRUE(rt.enableLine(2, 0));
        TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 5000, 30000000, 10000000, 0));
        rt.step(1, {}, nullptr, nullptr);
        TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 5000, 30000000, 10000000, 2));
        const auto available = rt.operationStore().budget->ledger.available_ul;
        QueueCommitFault fault{mode, false};
        g_op_media.ops = &ops; g_op_media.ctx = &fault;
        TEST_ASSERT_FALSE(rt.disableLine(2, 0, 3));
        TEST_ASSERT_TRUE(fault.wrote);
        TEST_ASSERT_TRUE(rt.watering().storeFenced());
        TEST_ASSERT_FALSE(rt.operationStoreReady());
        TEST_ASSERT_EQUAL_UINT64(available, rt.operationStore().budget->ledger.available_ul);
        TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Aborting, (int)rt.watering().phase());
        TEST_ASSERT_FALSE(rt.loop().manualDeliver(0, 1, 2, 0, 5000, 30000000, 10000000, 4));
        g_op_media.ops = nullptr; g_op_media.ctx = nullptr;
    }
}

static void check_disable_line_persistence_failure(bool previously_fenced)
{
    for (unsigned mode = 0; mode < 3; ++mode) {
        uint8_t bytes[512]; memset(bytes, 0xff, sizeof(bytes));
        irr_media_t media;
        irr_media_init(&media, IRR_MEDIA_FRAM, bytes, sizeof(bytes), 1);
        CcuRuntime rt; client_fixture(rt);
        enroll_fixture_lines(media);
        TEST_ASSERT_TRUE(rt.configureLineStore(&media, 0, sizeof(bytes)));
        TEST_ASSERT_TRUE(rt.enableLine(2, 0));
        TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 5000, 30000000, 10000000, 0));
        TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)rt.step(0, {}, nullptr, nullptr).kind);
        WateringCoordinator::Feedback fb;
        fb.vc_open_ack = true;
        rt.step(1000, fb, nullptr, nullptr);
        TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart,
            (int)rt.step(2000, fb, nullptr, nullptr).kind);
        const auto active = rt.watering().current().operation_id;
        TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 5000, 30000000, 10000000, 2000));
        const auto first = rt.watering().waitingAt(0)->operation_id;
        TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 5000, 30000000, 10000000, 2000));
        const auto second = rt.watering().waitingAt(1)->operation_id;
        if (mode == 0) media.fault.fail_write_off = 2u * IRR_LINE_STORE_RECORD_SIZE;
        else if (mode == 1) media.fault.tear_write_after = 1;
        else media.fault.fail_sync = true;

        if (previously_fenced) {
            /* An unrelated OFF fences the shared line store, not the healthy
             * operation journal or the already admitted work on line zero. */
            TEST_ASSERT_FALSE(rt.disableLine(2, 1, 2500));
            TEST_ASSERT_GREATER_THAN_UINT32(0, media.fault.faults);
            TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Delivering, (int)rt.watering().phase());
            TEST_ASSERT_EQUAL_UINT32(2, rt.watering().pendingCount());
            irr_fault_reset(&media.fault);
            TEST_ASSERT_FALSE(rt.enableLine(2, 0));
        }
        TEST_ASSERT_FALSE(rt.disableLine(2, 0, 3000));
        if (!previously_fenced) TEST_ASSERT_GREATER_THAN_UINT32(0, media.fault.faults);
        TEST_ASSERT_EQUAL_UINT64(active, rt.watering().current().operation_id);
        TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Aborting, (int)rt.watering().phase());
        TEST_ASSERT_EQUAL_UINT32(0, rt.watering().pendingCount());
        TEST_ASSERT_TRUE(rt.operationStoreReady());
        const irr_operation_id_t cancelled_ids[] = {first, second};
        for (auto cancelled : cancelled_ids) {
            irr_operation_store_entry_t entry{};
            TEST_ASSERT_TRUE(irr_operation_store_get(&rt.operationStore(), cancelled, &entry));
            TEST_ASSERT_TRUE(entry.terminal_committed);
            TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_CANCELLED, entry.view.outcome);
        }
        /* Even a one-shot failure must leave the line store fenced. */
        irr_fault_reset(&media.fault);
        TEST_ASSERT_FALSE(rt.enableLine(2, 0));
        irr_operation_key_t key{}; key.bytes[0] = 1;
        irr_operation_view_t view{}; bool duplicate = false;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_ARGUMENT,
            rt.startClientOperation(1, 1, key, 3000, view, duplicate));
        complete_abort(rt, 3000);
        TEST_ASSERT_FALSE(rt.enableLine(2, 0));
    }
}

static void test_disable_line_persistence_failure_still_stops_and_cancels(void)
{
    check_disable_line_persistence_failure(false);
}

static void test_disable_line_previously_fenced_store_still_stops_and_cancels(void)
{
    check_disable_line_persistence_failure(true);
}

static void test_line_store_journal_overlap_checks_are_symmetric(void)
{
    for (unsigned kind = 0; kind < 3; ++kind) {
        for (unsigned line_first = 0; line_first < 2; ++line_first) {
            for (unsigned geometry = 0; geometry < 3; ++geometry) {
                uint8_t bytes[2 * OP_REGION]; memset(bytes, 0xff, sizeof(bytes));
                irr_media_t media;
                irr_media_init(&media, IRR_MEDIA_FRAM, bytes, sizeof(bytes), 1);
                irr_media_t alias = media;
                const bool adjacent = geometry == 2;
                const uint32_t other_base = adjacent ? OP_REGION : 0;
                irr_media_t *other = geometry == 1 ? &alias : &media;
                CcuRuntime rt;
                if (kind == 0 && (!line_first || adjacent)) {
                    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
                        irr_operation_store_provision_empty(other, other_base, OP_REGION,
                                                            &g_storage_identity));
                }
                const auto attach_other = [&]() {
                    if (kind == 0) {
                        TEST_ASSERT_TRUE(rt.configureStorageIdentity(g_storage_identity));
                        TEST_ASSERT_TRUE(rt.configureCommonMeter(true));
                        TEST_ASSERT_TRUE(rt.configureBudgetProfile(irr_test_budget_profile(), true));
                        return rt.configureOperationStore(other, other_base, OP_REGION, 0);
                    }
                    if (kind == 1)
                        return rt.configureConfigurationStore(other, other_base, OP_REGION,
                            config_scratch, qualified_config, nullptr, 0) == IRR_CONFIG_OK;
                    return rt.configureClockStore(other, other_base, OP_REGION);
                };
                if (line_first) TEST_ASSERT_TRUE(rt.configureLineStore(&media, 0, OP_REGION));
                else TEST_ASSERT_TRUE(attach_other());
                uint8_t before[sizeof(bytes)]; memcpy(before, bytes, sizeof(bytes));
                const bool attached = line_first ? attach_other() :
                    rt.configureLineStore(&media, 0, OP_REGION);
                TEST_ASSERT_EQUAL_INT(adjacent, attached);
                /* Successful operation attachment can append budget records,
                 * but must leave the neighboring line region untouched. */
                TEST_ASSERT_EQUAL_MEMORY(before, bytes,
                    adjacent && line_first && kind == 0 ? OP_REGION : sizeof(bytes));
            }
        }
    }
}

static void test_disable_line_rejects_invalid_time_without_mutation(void)
{
    uint8_t bytes[512]; memset(bytes, 0xff, sizeof(bytes));
    irr_media_t media;
    irr_media_init(&media, IRR_MEDIA_FRAM, bytes, sizeof(bytes), 1);
    CcuRuntime rt; client_fixture(rt);
    enroll_fixture_lines(media);
    TEST_ASSERT_TRUE(rt.configureLineStore(&media, 0, sizeof(bytes)));
    TEST_ASSERT_TRUE(rt.enableLine(2, 0));
    TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 5000, 30000000, 10000000, 0));
    uint8_t before[sizeof(bytes)]; memcpy(before, bytes, sizeof(bytes));
    TEST_ASSERT_FALSE(rt.disableLine(2, 0, -1));
    TEST_ASSERT_FALSE(rt.disableLine(2, 0, IRR_TIME_NEVER));
    TEST_ASSERT_EQUAL_MEMORY(before, bytes, sizeof(bytes));
    TEST_ASSERT_EQUAL_UINT32(1, rt.watering().pendingCount());
}

static void test_line_off_blocks_manual_start(void)
{
    uint8_t line_bytes[512]; memset(line_bytes, 0xff, sizeof(line_bytes));
    irr_media_t line_media;
    irr_media_init(&line_media, IRR_MEDIA_FRAM, line_bytes, sizeof(line_bytes), 1);
    CcuRuntime rt;
    configure_operation_store(rt); config_inventory(rt); attach_config(rt);
    enroll_fixture_lines(line_media);
    TEST_ASSERT_TRUE(rt.configureLineStore(&line_media, 0, sizeof(line_bytes)));
    auto z = configured_zone();
    uint64_t id = 0, rev = 0;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, rt.upsertZoneConfiguration(z, 0, id, rev, 0));
    arm_config(rt); rt.loop().setAutomaticAdmissionEnabled(false);
    irr_operation_key_t key{}; key.bytes[0] = 1;
    irr_operation_view_t view{}; bool duplicate = false;
    TEST_ASSERT_TRUE(rt.disableLine(z.pc_serial, z.outlet, 10));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_ARGUMENT,
        rt.startClientOperation(id, rev, key, 10, view, duplicate));
}

static void test_serial_line_store_reorder_and_replacement(void)
{
    for (unsigned replacement = 0; replacement < 2; ++replacement) {
        uint8_t bytes[512]; memset(bytes, 0xff, sizeof(bytes));
        irr_media_t media;
        irr_media_init(&media, IRR_MEDIA_FRAM, bytes, sizeof(bytes), 1);
        irr_line_store_t provision;
        irr_line_store_init(&provision, &media, 0, sizeof(bytes));
        TEST_ASSERT_TRUE(irr_line_store_recover(&provision));
        const uint32_t serials[IRR_LINE_STORE_MAX_PCS] = {9, replacement ? 0u : 2u, 0, 0};
        TEST_ASSERT_TRUE(irr_line_store_reconcile(&provision, serials));
        TEST_ASSERT_TRUE(irr_line_store_enable_serial(&provision, 9, 0));
        if (!replacement) TEST_ASSERT_TRUE(irr_line_store_enable_serial(&provision, 2, 0));
        CcuRuntime rt;
        /* Discovery order differs from durable slot order, and can exceed four PCs. */
        for (uint32_t serial = 10; serial < 14; ++serial)
            TEST_ASSERT_TRUE(rt.commissioning().addDevice(serial, DeviceRole::Pc, serial));
        client_fixture(rt);
        TEST_ASSERT_TRUE(rt.commissioning().addDevice(9, DeviceRole::Pc, 9));
        uint8_t before[sizeof(bytes)]; memcpy(before, bytes, sizeof(bytes));
        TEST_ASSERT_TRUE(rt.configureLineStore(&media, 0, sizeof(bytes)));
        irr_ccu_readiness_t readiness{};
        TEST_ASSERT_TRUE(rt.readinessSnapshot(0, 1, readiness));
        TEST_ASSERT_EQUAL_INT(!replacement, readiness.selected_zone.enabled);
        TEST_ASSERT_EQUAL_MEMORY(before, bytes, sizeof(bytes));
        if (replacement) {
            TEST_ASSERT_FALSE(rt.enableLine(2, 0));
            TEST_ASSERT_FALSE(rt.disableLine(2, 0, 0));
            TEST_ASSERT_EQUAL_MEMORY(before, bytes, sizeof(bytes));
        } else {
            TEST_ASSERT_TRUE(rt.disableLine(2, 0, 0));
            TEST_ASSERT_TRUE(rt.readinessSnapshot(0, 1, readiness));
            TEST_ASSERT_FALSE(readiness.selected_zone.enabled);
            TEST_ASSERT_TRUE(rt.enableLine(2, 0));
            TEST_ASSERT_TRUE(rt.readinessSnapshot(0, 1, readiness));
            TEST_ASSERT_TRUE(readiness.selected_zone.enabled);
        }
        irr_operation_key_t key{}; key.bytes[0] = 1;
        irr_operation_view_t view{}; bool duplicate = false;
        TEST_ASSERT_EQUAL_INT(replacement ? IRR_OPERATION_STORE_ERR_ARGUMENT : IRR_OPERATION_STORE_OK,
            rt.startClientOperation(1, 1, key, 0, view, duplicate));
        irr_line_store_t recovered;
        irr_line_store_init(&recovered, &media, 0, sizeof(bytes));
        TEST_ASSERT_TRUE(irr_line_store_recover(&recovered));
        TEST_ASSERT_TRUE(irr_line_store_enabled_serial(&recovered, 9, 0));
        TEST_ASSERT_EQUAL_INT(!replacement, irr_line_store_enabled_serial(&recovered, 2, 0));
    }
}

static void test_empty_legacy_and_unrecognized_line_identities_stay_off(void)
{
    for (unsigned mode = 0; mode < 3; ++mode) {
        uint8_t bytes[512]; memset(bytes, 0xff, sizeof(bytes));
        irr_media_t media;
        irr_media_init(&media, IRR_MEDIA_FRAM, bytes, sizeof(bytes), 1);
        if (mode == 1) {
            irr_journal_t journal;
            irr_journal_init(&journal, &media, 0, sizeof(bytes));
            TEST_ASSERT_EQUAL_UINT32(0, irr_journal_recover(&journal));
            const uint8_t legacy[IRR_LINE_STORE_LEGACY_PAYLOAD_SIZE] = {1, 0, 0, 0, 15, 15, 15, 15};
            TEST_ASSERT_TRUE(irr_journal_append(&journal, IRR_JOURNAL_KIND_CHECKPOINT, legacy, sizeof(legacy)));
        } else if (mode == 2) {
            enroll_fixture_lines(media);
        }
        CcuRuntime rt; client_fixture(rt);
        TEST_ASSERT_TRUE(rt.commissioning().addDevice(9, DeviceRole::Pc, 9));
        uint8_t before[sizeof(bytes)]; memcpy(before, bytes, sizeof(bytes));
        TEST_ASSERT_TRUE(rt.configureLineStore(&media, 0, sizeof(bytes)));
        TEST_ASSERT_FALSE(rt.enableLine(9, 0)); /* commissioned but not enrolled */
        TEST_ASSERT_FALSE(rt.enableLine(99, 0)); /* uncommissioned */
        TEST_ASSERT_FALSE(rt.enableLine(1, 0)); /* wrong role */
        TEST_ASSERT_FALSE(rt.enableLine(0, 0));
        TEST_ASSERT_FALSE(rt.enableLine(2, IRR_LINE_STORE_MAX_LINES));
        if (mode != 2) TEST_ASSERT_FALSE(rt.enableLine(2, 0));
        TEST_ASSERT_EQUAL_MEMORY(before, bytes, sizeof(bytes));
        irr_ccu_readiness_t readiness{};
        TEST_ASSERT_TRUE(rt.readinessSnapshot(0, 1, readiness));
        TEST_ASSERT_FALSE(readiness.selected_zone.enabled);
        irr_operation_key_t key{}; key.bytes[0] = 1;
        irr_operation_view_t view{}; bool duplicate = false;
        const auto head = rt.operationStore().journal.head;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_ARGUMENT,
            rt.startClientOperation(1, 1, key, 0, view, duplicate));
        TEST_ASSERT_FALSE(rt.loop().manualDeliver(0, 1, 2, 0, 5000, 30000000, 10000000, 0));
        rt.loop().setAutomaticAdmissionEnabled(true);
        TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None,
            (int)rt.step(10000, {}, nullptr, nullptr).kind);
        TEST_ASSERT_EQUAL_UINT32(head, rt.operationStore().journal.head);
        TEST_ASSERT_EQUAL_UINT32(0, rt.loop().schedulesClaimed());
        TEST_ASSERT_EQUAL_MEMORY(before, bytes, sizeof(bytes));
    }
}

static void test_fault_event_wrappers_delegate_and_list(void)
{
    CcuRuntime rt;
    irr_operation_store_event_t events[8];
    size_t count = 0u, retained = 0u;
    uint64_t next = 0u;
    bool truncated = false;
    TEST_ASSERT_NOT_EQUAL(IRR_OPERATION_STORE_OK,
        rt.listFaultEvents(false, 0u, 8u, events, 8u, &count, &next, &retained,
                           &truncated));
    irr_operation_fault_key_t key = {};
    key.source = IRR_OPERATION_FAULT_SOURCE_PC;
    key.serial = 7u;
    key.code_len = 4u;
    memcpy(key.code, "pump", 4u);
    TEST_ASSERT_NOT_EQUAL(IRR_OPERATION_STORE_OK, rt.emitFaultEvents(&key, 1u));

    configure_operation_store(rt);
    TEST_ASSERT_TRUE(rt.operationStoreReady());
    const auto before = rt.operationStore().run_state;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, rt.emitFaultEvents(&key, 1u));
    count = 0u;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        rt.listFaultEvents(false, 0u, 8u, events, 8u, &count, &next, &retained,
                           &truncated));
    TEST_ASSERT_EQUAL_UINT32(1u, count);
    TEST_ASSERT_EQUAL_UINT8(IRR_OPERATION_EVENT_FAULT_RAISED, events[0].event_type);
    TEST_ASSERT_EQUAL_UINT32(7u, events[0].serial);
    TEST_ASSERT_EQUAL_MEMORY("pump", events[0].code, 4u);
    TEST_ASSERT_EQUAL_UINT32(1u, retained);

    uint32_t head = rt.operationStore().journal.head;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, rt.emitFaultEvents(&key, 1u));
    TEST_ASSERT_EQUAL_UINT32(head, rt.operationStore().journal.head);

    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, rt.emitFaultEvents(nullptr, 0u));
    count = 0u;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        rt.listFaultEvents(false, 0u, 8u, events, 8u, &count, &next, &retained,
                           &truncated));
    TEST_ASSERT_EQUAL_UINT32(2u, count);
    TEST_ASSERT_EQUAL_UINT8(IRR_OPERATION_EVENT_FAULT_CLEARED, events[0].event_type);
    TEST_ASSERT_EQUAL_UINT32(0u, rt.operationStore().fault_presence_count);
    TEST_ASSERT_EQUAL_MEMORY(&before, &rt.operationStore().run_state, sizeof(before));
}

static void test_soil_calibration_wrappers_delegate_and_preserve_state(void)
{
    CcuRuntime rt;
    irr_operation_calibration_t record{};
    bool unchanged = false;
    TEST_ASSERT_NOT_EQUAL(IRR_OPERATION_STORE_OK,
        rt.captureSoilCalibration(1234u, 200u, 800u, 1000u, -50, 100, record,
                                  unchanged));
    irr_operation_calibration_t listed[IRR_OPERATION_STORE_CALIBRATION_CAPACITY];
    size_t count = 0u;
    TEST_ASSERT_NOT_EQUAL(IRR_OPERATION_STORE_OK,
        rt.listSoilCalibrations(listed, IRR_OPERATION_STORE_CALIBRATION_CAPACITY,
                                &count));
    TEST_ASSERT_FALSE(rt.getSoilCalibration(1234u, record));

    configure_operation_store(rt);
    const auto before = rt.operationStore().run_state;
    const uint64_t next_id = rt.operationStore().next_id;
    const bool owned = rt.operationStore().run_guard_owned;
    const auto budget = *rt.operationStore().budget;

    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        rt.captureSoilCalibration(1234u, 200u, 800u, 1000u, -50, 100, record,
                                  unchanged));
    TEST_ASSERT_FALSE(unchanged);
    TEST_ASSERT_EQUAL_UINT32(1u, record.revision);
    TEST_ASSERT_EQUAL_UINT32(1234u, record.sensor_serial);
    TEST_ASSERT_EQUAL_UINT8(IRR_OPERATION_CALIBRATION_SOURCE_OPERATOR,
                            record.source);

    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_DUPLICATE,
        rt.captureSoilCalibration(1234u, 200u, 800u, 1000u, -50, 150, record,
                                  unchanged));
    TEST_ASSERT_TRUE(unchanged);
    TEST_ASSERT_EQUAL_UINT32(1u, record.revision);

    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        rt.captureSoilCalibration(1234u, 200u, 850u, 1000u, -50, 200, record,
                                  unchanged));
    TEST_ASSERT_EQUAL_UINT32(2u, record.revision);

    count = 0u;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        rt.listSoilCalibrations(listed, IRR_OPERATION_STORE_CALIBRATION_CAPACITY,
                                &count));
    TEST_ASSERT_EQUAL_UINT32(1u, count);
    TEST_ASSERT_EQUAL_UINT32(1234u, listed[0].sensor_serial);
    TEST_ASSERT_EQUAL_UINT32(2u, listed[0].revision);

    irr_operation_calibration_t got{};
    TEST_ASSERT_TRUE(rt.getSoilCalibration(1234u, got));
    TEST_ASSERT_EQUAL_UINT32(2u, got.revision);
    TEST_ASSERT_FALSE(rt.getSoilCalibration(4321u, got));

    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_ARGUMENT,
        rt.captureSoilCalibration(0u, 200u, 800u, 1000u, 0, 300, record,
                                  unchanged));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_ARGUMENT,
        rt.captureSoilCalibration(1234u, 800u, 200u, 1000u, 0, 300, record,
                                  unchanged));

    /* Calibration wrappers never change run, ID or budget state. */
    TEST_ASSERT_EQUAL_MEMORY(&before, &rt.operationStore().run_state,
                             sizeof(before));
    TEST_ASSERT_EQUAL_UINT64(next_id, rt.operationStore().next_id);
    TEST_ASSERT_EQUAL_INT(owned, rt.operationStore().run_guard_owned);
    TEST_ASSERT_EQUAL_MEMORY(&budget, rt.operationStore().budget, sizeof(budget));
}

static void test_zone_calibration_reference_matches_soil_serial_revision(void)
{
    CcuRuntime rt;
    configure_operation_store(rt);
    config_inventory(rt);
    attach_config(rt);

    irr_operation_calibration_t record{};
    bool unchanged = false;
    auto z = configured_zone(IRR_CONFIG_MOISTURE);
    uint64_t id = 0, rev = 0;
    z.soil_calibration_revision = 0; /* explicitly uncalibrated is accepted */
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK,
        rt.upsertZoneConfiguration(z, 0, id, rev, 0));

    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        rt.captureSoilCalibration(1u, 200u, 800u, 1000u, 0, 100, record,
                                  unchanged));
    TEST_ASSERT_EQUAL_UINT32(1u, record.revision);

    z.id = id;
    z.soil_calibration_revision = 1u; /* captured revision is accepted */
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK,
        rt.upsertZoneConfiguration(z, rev, id, rev, 0));
    irr_config_snapshot_t snapshot{};
    TEST_ASSERT_TRUE(rt.configurationSnapshot(snapshot));
    TEST_ASSERT_EQUAL_UINT64(2u, snapshot.revision);
    TEST_ASSERT_EQUAL_UINT32(1u, snapshot.zones[0].soil_calibration_revision);

    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        rt.captureSoilCalibration(1u, 200u, 850u, 1000u, 0, 200, record,
                                  unchanged));
    TEST_ASSERT_EQUAL_UINT32(2u, record.revision);

    uint64_t bad_id = 0, bad_rev = 0;
    z.soil_calibration_revision = 1u; /* stale revision is rejected */
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_INVALID,
        rt.upsertZoneConfiguration(z, rev, bad_id, bad_rev, 0));
    z.soil_calibration_revision = 2u; /* latest revision is accepted */
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK,
        rt.upsertZoneConfiguration(z, rev, id, rev, 0));
    z.soil_calibration_revision = 9u; /* missing revision is rejected */
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_INVALID,
        rt.upsertZoneConfiguration(z, rev, bad_id, bad_rev, 0));

    /* A calibration for another sensor does not qualify this zone's reference. */
    CcuRuntime foreign;
    configure_operation_store(foreign);
    config_inventory(foreign);
    attach_config(foreign);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        foreign.captureSoilCalibration(5u, 200u, 800u, 1000u, 0, 100, record,
                                       unchanged));
    TEST_ASSERT_EQUAL_UINT32(1u, record.revision);
    auto foreign_zone = configured_zone(IRR_CONFIG_MOISTURE);
    foreign_zone.soil_calibration_revision = 1u;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_INVALID,
        foreign.upsertZoneConfiguration(foreign_zone, 0, bad_id, bad_rev, 0));
}

static void test_line_store_rejects_attachment_with_queued_or_active_work(void)
{
    for (unsigned active = 0; active < 2; ++active) {
        uint8_t bytes[512]; memset(bytes, 0xff, sizeof(bytes));
        irr_media_t media;
        irr_media_init(&media, IRR_MEDIA_FRAM, bytes, sizeof(bytes), 1);
        enroll_fixture_lines(media); /* durable OFF */
        CcuRuntime rt;
        configure_operation_store(rt); commission_runtime(rt);
        if (active) {
            /* Ack fan-out and reach Delivering so abort expects PcStop. */
            TEST_ASSERT_TRUE(irr_operation_id_valid(start_delivery(rt)));
            TEST_ASSERT_TRUE(rt.watering().active());
        } else {
            TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 5000, 60000000, 30000000, 0));
            TEST_ASSERT_TRUE(rt.watering().hasQueuedWork());
        }
        uint8_t before[sizeof(bytes)]; memcpy(before, bytes, sizeof(bytes));
        const auto head = rt.operationStore().journal.head;
        TEST_ASSERT_FALSE(rt.configureLineStore(&media, 0, sizeof(bytes)));
        TEST_ASSERT_EQUAL_MEMORY(before, bytes, sizeof(bytes));
        TEST_ASSERT_EQUAL_UINT32(head, rt.operationStore().journal.head);
        TEST_ASSERT_EQUAL_UINT32(active ? 0 : 1, rt.watering().pendingCount());
        if (active) {
            rt.abortAll(1000);
            complete_abort(rt, 1000);
        }
        else TEST_ASSERT_EQUAL_INT((int)CcuRuntime::StopOperationResult::QueuedCancelled,
            (int)rt.stopOperation(1, 1000));
        /* Busy rejection must not consume the one-time attachment. */
        TEST_ASSERT_TRUE(rt.configureLineStore(&media, 0, sizeof(bytes)));
    }
}

static void test_line_store_rejects_attachment_with_pending_recovery(void)
{
    uint8_t bytes[512]; memset(bytes, 0xff, sizeof(bytes));
    irr_media_t media;
    irr_media_init(&media, IRR_MEDIA_FRAM, bytes, sizeof(bytes), 1);
    interrupted_recovery_fixture();
    CcuRuntime rt;
    TEST_ASSERT_TRUE(configure_fixture_store(rt, &g_op_media, 0, OP_REGION, 3000));
    TEST_ASSERT_TRUE(rt.commissioning().addDevice(1, DeviceRole::Vc, 1));
    TEST_ASSERT_TRUE(rt.commissioning().addDevice(2, DeviceRole::Pc, 2));
    TEST_ASSERT_TRUE(rt.recoveryCommandsPending());
    TEST_ASSERT_FALSE(rt.watering().active());
    TEST_ASSERT_FALSE(rt.watering().hasQueuedWork());
    uint8_t before[sizeof(bytes)]; memcpy(before, bytes, sizeof(bytes));
    TEST_ASSERT_FALSE(rt.configureLineStore(&media, 0, sizeof(bytes)));
    TEST_ASSERT_EQUAL_MEMORY(before, bytes, sizeof(bytes));
    TEST_ASSERT_TRUE(rt.recoveryCommandsPending());
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop, (int)rt.step(3000, {}, nullptr, nullptr).kind);
}

static void test_unmanaged_admission_checks_actual_request_line(void)
{
    for (unsigned entry = 0; entry < 2; ++entry) {
        uint8_t bytes[512]; memset(bytes, 0xff, sizeof(bytes));
        irr_media_t media;
        irr_media_init(&media, IRR_MEDIA_FRAM, bytes, sizeof(bytes), 1);
        enroll_fixture_lines(media);
        CcuRuntime rt;
        configure_operation_store(rt); commission_runtime(rt);
        TEST_ASSERT_TRUE(rt.configureLineStore(&media, 0, sizeof(bytes)));
        TEST_ASSERT_TRUE(rt.enableLine(2, 1)); /* unrelated outlet must not authorize zero */
        if (entry) {
            WateringEntry e{};
            e.destination = 0; e.pc_serial = 2; e.vc_serial = 1; e.valve_index = 1;
            TEST_ASSERT_TRUE(rt.loop().addEntry(e));
        }
        const auto head = rt.operationStore().journal.head;
        const auto available = rt.operationStore().budget->ledger.available_ul;
        TEST_ASSERT_FALSE(rt.loop().manualDeliver(0, 1, 2, 0, 5000, 60000000, 30000000, 0));
        DeliveryRequest request;
        request.destination = 0; request.pc_serial = 2; request.vc_serial = 1;
        request.valve_index = 0; request.volume_ul = 5000;
        request.deadline = 60000000; request.pc_permit_us = 30000000;
        TEST_ASSERT_FALSE(rt.watering().enqueue(request, 0));
        TEST_ASSERT_EQUAL_UINT32(head, rt.operationStore().journal.head);
        TEST_ASSERT_EQUAL_UINT64(available, rt.operationStore().budget->ledger.available_ul);
        TEST_ASSERT_FALSE(rt.watering().hasQueuedWork());
        TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)rt.step(0, {}, nullptr, nullptr).kind);
        TEST_ASSERT_TRUE(rt.enableLine(2, 0));
        TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 5000, 60000000, 30000000, 0));
        TEST_ASSERT_TRUE(rt.disableLine(2, 0, 0));
        TEST_ASSERT_FALSE(rt.watering().hasQueuedWork());
        TEST_ASSERT_TRUE(rt.enableLine(2, 0));
        TEST_ASSERT_TRUE(rt.watering().enqueue(request, 0));
    }
}

static void test_fault_ack_wrappers_delegate_and_refuse_detached(void)
{
    CcuRuntime rt;
    TEST_ASSERT_FALSE(rt.operationStoreReady());
    irr_operation_fault_ack_t listed[4];
    size_t count = 0u;
    TEST_ASSERT_NOT_EQUAL(IRR_OPERATION_STORE_OK,
        rt.acknowledgeFault(IRR_OPERATION_FAULT_SOURCE_WC, 0u, "rs485", 5u, 0));
    TEST_ASSERT_NOT_EQUAL(IRR_OPERATION_STORE_OK,
        rt.listFaultAcks(listed, 4u, &count));
    TEST_ASSERT_NOT_EQUAL(IRR_OPERATION_STORE_OK,
        rt.pruneFaultAcks(nullptr, 0u));

    configure_operation_store(rt);
    TEST_ASSERT_TRUE(rt.operationStoreReady());
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_ARGUMENT,
        rt.acknowledgeFault(IRR_OPERATION_FAULT_SOURCE_WC, 0u, nullptr, 0u, 10));

    const auto before = rt.operationStore().run_state;
    const uint64_t next_id = rt.operationStore().next_id;
    const bool latched = rt.operationStore().recovery_latched;
    const bool owned = rt.operationStore().run_guard_owned;

    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        rt.acknowledgeFault(IRR_OPERATION_FAULT_SOURCE_PC, 7u, "pump", 4u, 50));
    count = 0u;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        rt.listFaultAcks(listed, 4u, &count));
    TEST_ASSERT_EQUAL_UINT32(1u, count);
    TEST_ASSERT_EQUAL_UINT32(7u, listed[0].serial);
    TEST_ASSERT_EQUAL_MEMORY("pump", listed[0].code, 4u);
    TEST_ASSERT_EQUAL_INT64(50, listed[0].acked_us);

    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, rt.pruneFaultAcks(nullptr, 0u));
    count = 99u;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        rt.listFaultAcks(listed, 4u, &count));
    TEST_ASSERT_EQUAL_UINT32(0u, count);

    TEST_ASSERT_EQUAL_MEMORY(&before, &rt.operationStore().run_state, sizeof(before));
    TEST_ASSERT_EQUAL_UINT64(next_id, rt.operationStore().next_id);
    TEST_ASSERT_EQUAL_INT(latched, rt.operationStore().recovery_latched);
    TEST_ASSERT_EQUAL_INT(owned, rt.operationStore().run_guard_owned);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_line_store_rejects_attachment_with_queued_or_active_work);
    RUN_TEST(test_line_store_rejects_attachment_with_pending_recovery);
    RUN_TEST(test_unmanaged_admission_checks_actual_request_line);
    RUN_TEST(test_serial_line_store_reorder_and_replacement);
    RUN_TEST(test_empty_legacy_and_unrecognized_line_identities_stay_off);
    RUN_TEST(test_queue_snapshot_original_timing_boundaries_and_nonmutation);
    RUN_TEST(test_queue_cancel_authority_membership_commit_and_single_credit);
    RUN_TEST(test_queue_cancel_queued_to_active_race_never_stops);
    RUN_TEST(test_queue_original_civil_bounds_and_safe_large_remaining);
    RUN_TEST(test_queue_cancel_validates_actual_media_authority_and_read_failure);
    RUN_TEST(test_queue_reset_never_compares_original_deadline_in_new_boot_domain);
    RUN_TEST(test_queue_cancel_rejects_same_authority_same_head_changed_ledger_image);
    RUN_TEST(test_queue_cancel_write_sync_readback_ambiguity_fences_without_credit);
    RUN_TEST(test_typed_lookup_scans_evicted_keyed_and_unkeyed_results_and_preserves_errors);
    RUN_TEST(test_client_manual_queue_capacity_retry_and_middle_cancellation);
    RUN_TEST(test_client_waiting_admission_preserves_budget_revision_and_arm_gates);
    RUN_TEST(test_client_queue_cannot_replace_moisture_pending_or_escape_failed_admit);
    RUN_TEST(test_bootstrap_off_multizone_policy_prefixes_before_either_first_open);
    RUN_TEST(test_bound_idle_edit_close_and_every_cross_journal_record_prefix);
    RUN_TEST(test_bound_multizone_revision_edit_preserves_recurrence_exclusions);
    RUN_TEST(test_idle_recovery_requires_fresh_evidence_and_separate_explicit_open);
    RUN_TEST(test_idle_recovery_config_revocation_and_wet_crash_remain_fenced);
    RUN_TEST(test_idle_recovery_sync_failure_is_fenced_but_audit_survives_cold_readback);
    RUN_TEST(test_owner_preview_claim_clock_offset_and_storage_purity);
    RUN_TEST(test_owner_preview_pending_scan_does_not_advance_or_resync);
    RUN_TEST(test_owner_preview_modes_invalid_clock_and_unavailable);
    RUN_TEST(test_readiness_unconfigured_boot_and_bad_zone_are_pure_diagnostics);
    RUN_TEST(test_readiness_live_gates_stale_clock_and_scoped_zone_inhibits);
    RUN_TEST(test_configured_off_disables_zone_readiness);
    RUN_TEST(test_absent_manual_policy_blocks_start);
    RUN_TEST(test_line_off_blocks_manual_start);
    RUN_TEST(test_off_blocks_automatic_admission_without_policy_debit);
    RUN_TEST(test_disable_line_cancels_adjacent_entries_and_preserves_other_line);
    RUN_TEST(test_unready_line_store_blocks_automatic_admission);
    RUN_TEST(test_unmanaged_manual_obeys_attached_line_off);
    RUN_TEST(test_line_store_attachment_rejected_during_admitted_work);
    RUN_TEST(test_disable_line_reports_cancellation_commit_failure);
    RUN_TEST(test_disable_line_persistence_failure_still_stops_and_cancels);
    RUN_TEST(test_disable_line_previously_fenced_store_still_stops_and_cancels);
    RUN_TEST(test_line_store_journal_overlap_checks_are_symmetric);
    RUN_TEST(test_disable_line_rejects_invalid_time_without_mutation);
    RUN_TEST(test_readiness_revoked_cold_disabled_and_pending_recovery);
    RUN_TEST(test_readiness_clock_persistence_fence_and_clean_freeze_are_pure);
    RUN_TEST(test_clean_moisture_policy_survives_close_cold_open_without_reset);
    RUN_TEST(test_clean_configuration_authority_and_known_budget_are_required);
    RUN_TEST(test_clean_three_cold_cycles_are_read_only_until_qualified_open);
    RUN_TEST(test_clean_desired_disabled_requires_explicit_qualified_enable);
    RUN_TEST(test_clean_missing_stale_wrong_scope_and_unqualified_sessions_stay_fenced);
    RUN_TEST(test_clean_changed_session_without_zero_proof_revokes_quiescence);
    RUN_TEST(test_clean_counter_update_invalidates_without_feedback_step);
    RUN_TEST(test_clean_closed_observed_flow_durably_revokes_old_close);
    RUN_TEST(test_clean_future_sample_cannot_authorize_close);
    RUN_TEST(test_clean_stop_flow_renews_after_idle_but_not_after_gap_or_flow);
    RUN_TEST(test_clean_freezes_configuration_and_qualification_digest_mismatch);
    RUN_TEST(test_import_atomic_prepares_one_rebind_covering_the_whole_import);
    RUN_TEST(test_import_atomic_emits_config_commit_and_reset_events);
    RUN_TEST(test_import_atomic_event_append_failure_fences_without_rollback);
    RUN_TEST(test_import_atomic_preflight_refusal_leaves_no_prepared_rebind);
    RUN_TEST(test_import_atomic_commit_refusal_cancels_prepared_rebind);
    RUN_TEST(test_import_atomic_clean_frozen_refuses_without_writes);
    RUN_TEST(test_clean_busy_close_preserves_live_delivery_and_safe_stop);
    RUN_TEST(test_clean_close_policy_and_close_sync_faults_fence_admission);
    RUN_TEST(test_clean_open_sync_fault_fences_and_closed_abort_is_durable);
    RUN_TEST(test_owner_budget_is_required_and_inventory_is_never_guessed);
    RUN_TEST(test_owner_profile_mismatch_and_unsupported_draws_never_enable);
    RUN_TEST(test_shared_preflight_refusal_never_debits_policy_or_allocates_id);
    RUN_TEST(test_shared_budget_competing_real_triggers_and_duplicate_charge_once);
    RUN_TEST(test_failed_shared_terminal_keeps_reservation_and_stop_possible);
    RUN_TEST(test_shared_predispatch_cancel_refunds_only_real_shared_reservation);
    RUN_TEST(test_shared_unknown_meter_terminal_preserves_lower_bound_and_fences);
    RUN_TEST(test_shared_cap_and_interval_preflight_remains_before_policy);
    RUN_TEST(test_shared_all_sixteen_slots_survive_repeated_cold_rebase_and_cache_eviction);
    RUN_TEST(test_budget_write_failure_still_stops_real_pc_kernel);
    RUN_TEST(test_client_retry_reads_original_before_every_owner_gate);
    RUN_TEST(test_client_retry_after_pc_start_terminal_and_future_key);
    RUN_TEST(test_policy_reservation_and_admit_failure_reopen_conservatively);
    RUN_TEST(test_policy_claim_reopens_independently_of_configuration_revision);
    RUN_TEST(test_client_retry_uses_journal_after_eviction_and_volume_edit);
    RUN_TEST(test_policy_moisture_duplicate_never_debits_twice);
    RUN_TEST(test_failed_policy_barrier_does_not_suppress_active_stop);
    RUN_TEST(test_client_unchanged_zone_admits_and_retries_global_revision);
    RUN_TEST(test_moisture_queued_stop_reconciles_evicted_terminal_without_refund);
    RUN_TEST(test_moisture_active_abort_reconciles_terminal_and_allows_after_soak);
    RUN_TEST(test_failed_moisture_terminal_keeps_pending_and_holds_soak);
    RUN_TEST(test_retained_moisture_soak_edits_rejected_before_ack_and_reopen);
    RUN_TEST(test_retained_moisture_cap_edits_rejected_and_sticky_evidence_reopens);
    RUN_TEST(test_owner_config_cas_noop_and_checked_dose);
    RUN_TEST(test_owner_config_runtime_request_and_busy_edit);
    RUN_TEST(test_owner_config_eight_plants_and_per_zone_request);
    RUN_TEST(test_owner_config_queued_and_recovery_edits_rejected);
    RUN_TEST(test_owner_config_recovery_fence_and_manual_escape_limits);
    RUN_TEST(test_owner_config_full_failure_ambiguity_and_restart);
    RUN_TEST(test_import_atomic_refusals_leave_configuration_and_journal_unchanged);
    RUN_TEST(test_import_atomic_crash_before_commit_keeps_preimport_generation);
    RUN_TEST(test_import_atomic_commit_survives_cold_recovery);
    RUN_TEST(test_owner_config_torn_write_and_rejected_recovery);
    RUN_TEST(test_owner_config_regions_capabilities_binding_and_delete);
    RUN_TEST(test_owner_config_moisture_uses_bound_soil_without_schedule_dose);
    RUN_TEST(test_owner_config_moisture_elapsed_cap_uses_civil_start_epoch);
    RUN_TEST(test_owner_config_moisture_elapsed_cap_blocks_without_civil_clock);
    RUN_TEST(test_owner_config_off_pyramid_and_abort_survive_edits);
    RUN_TEST(test_owner_config_stale_missing_soil_never_falls_back);
    RUN_TEST(test_owner_config_advancing_time_reaches_pc_start_with_bounded_grant);
    RUN_TEST(test_owner_config_off_to_policy_after_idle_in_same_owner);
    RUN_TEST(test_boot_ready);
    RUN_TEST(test_unconfigured_operation_store_blocks_boot_readiness);
    RUN_TEST(test_configured_operation_store_completes_readiness);
    RUN_TEST(test_runtime_fails_closed_without_operation_store);
    RUN_TEST(test_dispatch_intent_failure_blocks_vc_open);
    RUN_TEST(test_failed_store_reconfiguration_revokes_readiness);
    RUN_TEST(test_recovered_pre_dispatch_admission_is_cancelled);
    RUN_TEST(test_recovered_post_dispatch_work_is_uncertain_and_inhibited);
    RUN_TEST(test_uncertainty_stays_inhibited_on_a_second_restart);
    RUN_TEST(test_recovery_gate_drains_idle_queue_and_handles_cancel_failure);
    RUN_TEST(test_unconfigured_startup_does_not_poison_clean_commissioning);
    RUN_TEST(test_boot_recovery_requests_stop_before_readiness);
    RUN_TEST(test_watering_step_opens_vc);
    RUN_TEST(test_late_boot_results_accepted);
    RUN_TEST(test_step_gated_on_boot_readiness);
    RUN_TEST(test_discovery_does_not_establish_arming);
    RUN_TEST(test_status_source_and_phase_are_bound_to_active_delivery);
    RUN_TEST(test_aborted_phase_accepts_stop_and_close_acks);
    RUN_TEST(test_discovery_bridge_rejects_invalid_identity);
    RUN_TEST(test_readiness_failure_preserves_stop_and_isolation);
    RUN_TEST(test_runtime_stop_active_reports_acceptance_not_terminal);
    RUN_TEST(test_runtime_stop_queued_reports_durable_cancellation);
    RUN_TEST(test_runtime_stop_unknown_id_is_rejected);
    RUN_TEST(test_runtime_queued_stop_storage_failure_fences_admission);
    RUN_TEST(test_runtime_abort_all_cancels_queue_then_stops_active);
    RUN_TEST(test_runtime_abort_all_storage_failure_still_stops_active);
    RUN_TEST(test_c_bridge_reports_store_not_ready);
    RUN_TEST(test_c_bridge_tick_propagates_pc_dose_validity);
    RUN_TEST(test_c_bridge_tick_keeps_invalid_pc_dose_unknown);
    RUN_TEST(test_c_bridge_tick_fault_with_completion_is_uncertain);
    RUN_TEST(test_c_bridge_stop_operation_returns_typed_outcome);
    RUN_TEST(test_c_bridge_abort_all_requests_stop_and_cancels_queue);
    RUN_TEST(test_c_bridge_invalid_time_stop_rejects_but_abort_proceeds);
    RUN_TEST(test_calendar_admission_uses_clock_not_uptime);
    RUN_TEST(test_expired_clock_blocks_calendar_but_not_manual_stop);
    RUN_TEST(test_runtime_reset_requires_new_calendar_evidence);
    RUN_TEST(test_clock_checkpoint_restores_context_not_running_time);
    RUN_TEST(test_civil_corrections_do_not_extend_delivery_deadlines);
    RUN_TEST(test_clock_checkpoint_failure_fences_calendar_not_stop);
    RUN_TEST(test_failed_reset_checkpoint_still_invalidates_time);
    RUN_TEST(test_clock_checkpoint_full_and_late_attachment_fail_safely);
    RUN_TEST(test_clock_and_operation_regions_cannot_overlap);
    RUN_TEST(test_c_clock_ports_publish_checked_evidence);
    RUN_TEST(test_overlapping_reconfiguration_revokes_prior_operation_run);
    RUN_TEST(test_moisture_tracks_completion_while_clock_is_unavailable);
    RUN_TEST(test_moisture_tracks_completion_while_boot_is_unavailable);
    RUN_TEST(test_boot_recovery_timeout_boundaries_and_busy_reconfigure);
    RUN_TEST(test_unroutable_recovery_exhausts_without_skipping_known_valve);
    RUN_TEST(test_recovery_vcless_and_failed_reconciliation_write);
    RUN_TEST(test_recovery_events_correlate_earlier_outstanding_targets);
    RUN_TEST(test_boot_recovery_uses_marked_terminal_but_not_guessed_legacy_binding);
    RUN_TEST(test_store_reconfiguration_cannot_drop_live_or_queued_work);
    RUN_TEST(test_recovery_clock_horizon_never_grants_a_new_lease);
    RUN_TEST(test_late_recovery_routes_do_not_restart_expired_waits);
    RUN_TEST(test_runtime_identity_is_independent_and_store_attachment_is_permanent);
    RUN_TEST(test_storage_loss_or_foreign_identity_cannot_become_fresh_ready_state);
    RUN_TEST(test_c_identity_bounds_and_idle_invalid_time_reconfiguration);
    RUN_TEST(test_unclean_completed_run_does_not_restore_admission);
    RUN_TEST(test_abort_all_without_active_work_revokes_future_admission);
    RUN_TEST(test_run_guard_requires_explicit_intent_and_cannot_be_passed_by_ack);
    RUN_TEST(test_guard_reverification_never_adopts_mutable_media_or_geometry);
    RUN_TEST(test_failed_guard_or_reverification_cannot_restore_authority);
    RUN_TEST(test_c_run_guard_ports_cannot_resume_after_abort_or_cold_recovery);
    RUN_TEST(test_initial_reset_report_does_not_forbid_a_fresh_explicit_claim);
    RUN_TEST(test_direct_preclaim_abort_cannot_be_forgotten_by_configuration);
    RUN_TEST(test_c_bridge_recovery_serializes_original_operation);
    RUN_TEST(test_fault_ack_wrappers_delegate_and_refuse_detached);
    RUN_TEST(test_fault_event_wrappers_delegate_and_list);
    RUN_TEST(test_soil_calibration_wrappers_delegate_and_preserve_state);
    RUN_TEST(test_zone_calibration_reference_matches_soil_serial_revision);
    return UNITY_END();
}
