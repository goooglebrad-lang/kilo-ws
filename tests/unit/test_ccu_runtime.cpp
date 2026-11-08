// Requirements: WC-T-010
#include "unity.h"

#include <cstring>
#include <new>
#include <type_traits>

#include "controllers/wc/ccu/ccu_runtime.h"
#include "shared/comm/message.h"
#include "shared/data/media.h"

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

static bool configure_fixture_store(CcuRuntime &rt, irr_media_t *media,
    uint32_t base, uint32_t size, irr_time_us now)
{
    if (!rt.configureStorageIdentity(g_storage_identity) ||
        !rt.configureOperationStore(media, base, size, now)) return false;
    /* Explicit first-run authorization for a fresh synthetic asset only.
     * Never resume an older journal or adopt its recovered run identifier. */
    if (rt.operationStore().journal.count == 1u && rt.operationStore().run_guard_id == 0u)
        return rt.beginControlRun(now);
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
    TEST_ASSERT_TRUE(irr_ccu_runtime_configure_operation_store(
        &g_op_media, 0u, OP_REGION, 0));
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
    configure_operation_store(rt);
    commission_runtime(rt);
    WateringEntry e{};
    e.destination = 0;
    e.vc_serial = 1;
    e.pc_serial = 2;
    e.deadline_us = 60000000;
    e.permit_us = 30000000;
    e.moisture_enabled = true;
    e.moisture = {5000, 15000, 300, 600, 30, 1000000, 0, 15000, 3};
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
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_SUCCESS, entry.view.outcome);
    TEST_ASSERT_EQUAL_UINT64(5000u, entry.view.common_meter_ul);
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
        if (fail == 1u) g_op_media.fault.fail_write_off = 207u; /* identity + guard + ADMIT + intent */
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
    irr_operation_store_init(&additional, &g_op_media, 0u, OP_REGION);
    (void)irr_operation_store_recover(&additional);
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
    irr_operation_store_init(&reconciled, &g_op_media, 0u, OP_REGION);
    (void)irr_operation_store_recover(&reconciled);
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
    TEST_ASSERT_TRUE(configure_fixture_store(legacy, &g_op_media, 0u, OP_REGION, 2000));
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
    TEST_ASSERT_TRUE(rt.configureOperationStore(&g_op_media, 0u, OP_REGION, 0));
    commission_runtime(rt);
    for (uint32_t id = 1; id <= 3; ++id) rt.recordBootCheck(id, true, 0);
    TEST_ASSERT_TRUE(rt.beginControlRun(0));
    TEST_ASSERT_TRUE(rt.bootReady(0));
    irr_operation_store_t bare;
    irr_operation_store_init(&bare, &g_op_media, 0u, OP_REGION);
    (void)irr_operation_store_recover(&bare);
    TEST_ASSERT_TRUE(bare.ready);
    TEST_ASSERT_FALSE(rt.watering().attachOperationStore(nullptr));
    TEST_ASSERT_FALSE(rt.watering().attachOperationStore(&bare));
    TEST_ASSERT_EQUAL_UINT32(2u, rt.operationStore().journal.count);
    TEST_ASSERT_TRUE(rt.loop().manualDeliver(0, 1, 2, 0, 5000,
                                            60000000, 30000000, 0));
    TEST_ASSERT_EQUAL_UINT32(3u, rt.operationStore().journal.count); /* checked store, not volatile */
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
    TEST_ASSERT_TRUE(rt.configureOperationStore(&g_op_media, 0u, OP_REGION, 0));
    commission_runtime(rt);
    for (uint32_t check = 1; check <= 3; ++check) rt.recordBootCheck(check, true, 0);
    rt.recordBootCheck(IRR_CCU_BOOT_CHECK_RUN_GUARD, true, 0);
    TEST_ASSERT_FALSE(rt.bootReady(0));
    TEST_ASSERT_TRUE(rt.controlSuspended());
    TEST_ASSERT_FALSE(rt.recoveryRequired());
    TEST_ASSERT_EQUAL_UINT32(1u, rt.operationStore().journal.count);
    TEST_ASSERT_TRUE(rt.beginControlRun(0));
    TEST_ASSERT_TRUE(rt.bootReady(0));
    TEST_ASSERT_TRUE(rt.beginControlRun(0)); /* current claim is idempotent */
    TEST_ASSERT_EQUAL_UINT32(2u, rt.operationStore().journal.count);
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
        TEST_ASSERT_TRUE(rt.configureOperationStore(&g_op_media, 0u, OP_REGION, 0));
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
    TEST_ASSERT_TRUE(rt.configureOperationStore(&g_op_media, 0u, OP_REGION, 0));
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

int main(void)
{
    UNITY_BEGIN();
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
    return UNITY_END();
}
