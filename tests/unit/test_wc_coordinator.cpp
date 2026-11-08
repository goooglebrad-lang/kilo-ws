// Requirements: WC-T-007
#include "unity.h"

#include <cstring>

#include "controllers/wc/ccu/wc_coordinator.h"
#include "shared/data/media.h"
#include "shared/data/operation_store.h"

extern "C" {
#include "controllers/pc/pc_controller.h"
#include "controllers/vc/vc_controller.h"
}

using namespace irr::wc;
using Feedback = WateringCoordinator::Feedback;

extern "C" void setUp(void) {}
extern "C" void tearDown(void) {}

/* Harness that applies coordinator commands to real irr_vc_t / irr_pc_t cores
 * and reports their observed state back as coordinator feedback. */
struct Harness {
    static const uint32_t kVcAddr = 100;

    irr_vc_t vc;
    irr_pc_t pc;
    bool vc_should_open = false;
    bool pc_valve_open = false;
    uint64_t pc_pulses = 0;
    uint64_t pc_target_ul = 0;
    irr_time_us pc_deadline = 0;
    irr_time_us pc_permit = 0;

    void init()
    {
        irr_vc_config_t vc_cfg;
        irr_vc_config_default(&vc_cfg);
        vc_cfg.address = kVcAddr;
        irr_vc_init(&vc, &vc_cfg);
        irr_vc_boot(&vc, kVcAddr, 0);

        irr_pc_config_t pc_cfg;
        irr_pc_config_default(&pc_cfg);
        pc_cfg.ul_per_pulse = 500;
        pc_cfg.prime_us = 0;
        pc_cfg.coast_us = 0;
        irr_pc_init(&pc, &pc_cfg);
        irr_pc_reset(&pc, 0);
    }

    void apply(const WcCommand &cmd, irr_time_us now)
    {
        switch (cmd.kind) {
        case WcCmdKind::VcOpen:
            vc_should_open = true;
            irr_vc_command(&vc, kVcAddr, IRR_VC_CMD_OPEN, cmd.lease_us, now);
            break;
        case WcCmdKind::VcClose:
            vc_should_open = false;
            irr_vc_command(&vc, kVcAddr, IRR_VC_CMD_CLOSE, 0, now);
            break;
        case WcCmdKind::VcRenew:
            irr_vc_command(&vc, kVcAddr, IRR_VC_CMD_RENEW, cmd.lease_us, now);
            break;
        case WcCmdKind::PcStart: {
            irr_pc_order_t o;
            o.valve_index = 0;
            o.volume_ul = pc_target_ul;
            o.deadline = pc_deadline;
            o.permit_expiry = now + pc_permit;
            irr_pc_start_op(&pc, &o, cmd.operation_id, now);
            break;
        }
        case WcCmdKind::PcStop:
            irr_pc_stop_op(&pc, cmd.operation_id, now);
            break;
        case WcCmdKind::PcRenew:
            irr_pc_renew_op(&pc, cmd.operation_id, cmd.renewal_seq, pc_permit,
                            now);
            break;
        case WcCmdKind::None:
        default:
            break;
        }
    }

    Feedback feedback(irr_time_us now)
    {
        Feedback fb;

        irr_vc_inputs_t vi;
        memset(&vi, 0, sizeof(vi));
        vi.feedback_supported = true;
        vi.open_feedback = vc_should_open;
        vi.closed_feedback = !vc_should_open;
        vi.coil_current_ma.quality = IRR_QUALITY_VALID;
        vi.coil_ok = true;
        vi.supply_mv.quality = IRR_QUALITY_VALID;
        vi.supply_ok = true;
        vi.now_us = now;
        irr_vc_outputs_t vo;
        irr_vc_step(&vc, &vi, &vo);
        fb.vc_open_ack = (vc.state == IRR_VC_STATE_OPEN);
        fb.vc_closed_ack = (vc.state == IRR_VC_STATE_IDLE);

        irr_pc_inputs_t pi;
        memset(&pi, 0, sizeof(pi));
        pi.pressure_in_pa.value = 300000;
        pi.pressure_in_pa.quality = IRR_QUALITY_VALID;
        pi.pressure_out_pa.value = 300000;
        pi.pressure_out_pa.quality = IRR_QUALITY_VALID;
        pi.flow_lps.value = pc_valve_open ? 500 : 0;
        pi.flow_lps.scale = -3;
        pi.flow_lps.quality = IRR_QUALITY_VALID;
        pi.tank_level.value = 1000;
        pi.tank_level.quality = IRR_QUALITY_VALID;
        pi.flow_sensor_ok = true;
        pi.reserve_pump_installed = true;
        pi.isolation_available = true;
        pi.isolation_verified = true;
        pi.now_us = now;
        if (pc_valve_open) {
            pc_pulses += 1;
        }
        pi.flow_pulses = pc_pulses;
        irr_pc_outputs_t po;
        irr_pc_step(&pc, &pi, &po);
        pc_valve_open = po.valve_open;
        fb.pc_terminal = (po.state == IRR_PC_STATE_STOPPED ||
                          po.state == IRR_PC_STATE_FAULT);
        fb.pc_fault = (po.state == IRR_PC_STATE_FAULT ||
                       po.fault != IRR_PC_FAULT_NONE);
        fb.pc_dose_complete = po.dose_complete;
        fb.pc_dose_validity = irr_pc_measured_dose(&pc, &fb.pc_dose_ul);
        return fb;
    }
};

static void commission(CommissioningCoordinator &c, uint32_t vc_serial,
                       uint32_t pc_serial)
{
    c.addDevice(vc_serial, DeviceRole::Vc, 100);
    c.addDevice(pc_serial, DeviceRole::Pc, 200);
    c.bindDestination(vc_serial, 0);
    TEST_ASSERT_TRUE(c.bindZone(42u, 0, pc_serial, vc_serial, 0)); /* fixture identity */
    c.arm(vc_serial);
    c.arm(pc_serial);
}

static void commission_three(CommissioningCoordinator &c)
{
    c.addDevice(1, DeviceRole::Vc, 100);
    c.addDevice(3, DeviceRole::Vc, 101);
    c.addDevice(5, DeviceRole::Vc, 102);
    c.addDevice(2, DeviceRole::Pc, 200);
    c.bindDestination(1, 0);
    c.bindDestination(3, 1);
    c.bindDestination(5, 2);
    TEST_ASSERT_TRUE(c.bindZone(42u, 0, 2, 1, 0));
    TEST_ASSERT_TRUE(c.bindZone(73u, 1, 2, 3, 0));
    TEST_ASSERT_TRUE(c.bindZone(94u, 2, 2, 5, 0));
    c.arm(1);
    c.arm(2);
    c.arm(3);
    c.arm(5);
}

static DeliveryRequest request(int dest, uint32_t vc, uint32_t pc,
                               uint64_t volume_ul, irr_time_us deadline,
                               irr_time_us permit)
{
    DeliveryRequest r;
    r.destination = dest;
    r.vc_serial = vc;
    r.pc_serial = pc;
    r.volume_ul = volume_ul;
    r.deadline = deadline;
    r.pc_permit_us = permit;
    return r;
}

static void test_full_delivery_uses_real_cores(void)
{
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);

    Harness h;
    h.init();
    h.pc_target_ul = 5000; /* 10 pulses */
    h.pc_deadline = 10000000;
    h.pc_permit = 3000000;

    DeliveryRequest r = request(0, 1, 2, 5000, 10000000, 3000000);
    TEST_ASSERT_TRUE(w.enqueue(r));

    Feedback fb;
    irr_time_us now = 0;
    for (int i = 0; i < 100 && w.phase() != DeliveryPhase::Done; i++) {
        now = (irr_time_us)i * 1000;
        WcCommand cmd = w.step(now, fb);
        h.apply(cmd, now);
        fb = h.feedback(now);
    }

    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Done, (int)w.phase());
    TEST_ASSERT_EQUAL_UINT64(5000, w.volumeAccounted(0));
    /* The real PC core actually delivered the ordered dose. */
    TEST_ASSERT_TRUE(fb.pc_dose_complete);
    TEST_ASSERT_TRUE(fb.pc_terminal);
}

static void test_lost_vc_ack_waits(void)
{
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);

    w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000));

    Feedback fb; /* no ack ever reported */
    WcCommand cmd = w.step(0, fb); /* PrepareVc -> VcOpen */
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)cmd.kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::AwaitVcAck, (int)w.phase());

    /* Without the VC ACK the pump never starts (SC27). */
    for (int i = 1; i < 20; i++) {
        cmd = w.step((irr_time_us)i * 1000, fb);
        TEST_ASSERT_NOT_EQUAL((int)WcCmdKind::PcStart, (int)cmd.kind);
    }
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::AwaitVcAck, (int)w.phase());
}

static void test_serialized_deliveries_separate_accounting(void)
{
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    /* Two destinations with two VCs. */
    c.addDevice(1, DeviceRole::Vc, 100);
    c.addDevice(3, DeviceRole::Vc, 101);
    c.addDevice(2, DeviceRole::Pc, 200);
    c.bindDestination(1, 0);
    c.bindDestination(3, 1);
    c.arm(1);
    c.arm(2);
    c.arm(3);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);
    s.noteLink(3, true, 0);

    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000)));
    TEST_ASSERT_TRUE(w.enqueue(request(1, 3, 2, 7000, 10000000, 3000000)));

    Feedback fb;
    /* First request must be the only active destination. */
    WcCommand cmd = w.step(0, fb);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)cmd.kind);
    TEST_ASSERT_EQUAL_UINT32(1, cmd.serial); /* destination 0's VC */

    /* No simultaneous destination: second request is queued. */
    TEST_ASSERT_FALSE(w.active() == false);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::AwaitVcAck, (int)w.phase());
    TEST_ASSERT_EQUAL_UINT64(0, w.volumeAccounted(0));
    TEST_ASSERT_EQUAL_UINT64(0, w.volumeAccounted(1));
}

static void test_lease_margin_renew(void)
{
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);

    w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000));

    WcCommand cmd = w.step(0, {});
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)cmd.kind);

    /* The VC confirms a much shorter lease than requested (clock skew), so the
     * PC permit is not yet allowed -> the coordinator renews first. */
    s.setLease(1, 1000);
    Feedback fb;
    fb.vc_open_ack = true;
    cmd = w.step(1, fb);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcRenew, (int)cmd.kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::AwaitVcAck, (int)w.phase());
}

static void test_pc_only_loss_aborts(void)
{
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);

    w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000));

    Feedback fb;
    w.step(0, fb);        /* VcOpen */
    fb.vc_open_ack = true;
    w.step(1, fb);        /* -> StartPc */
    WcCommand cmd = w.step(2, fb);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart, (int)cmd.kind);

    /* PC link drops mid-delivery -> abort and close the VC (SC73). */
    s.noteLink(2, false, 3);
    cmd = w.step(3, fb);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Aborted, (int)w.phase());
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose, (int)cmd.kind);
}

static void test_vc_only_loss_stops_pc(void)
{
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);

    w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000));

    Feedback fb;
    w.step(0, fb);
    fb.vc_open_ack = true;
    w.step(1, fb);
    w.step(2, fb); /* PcStart -> Delivering */

    /* Active VC link drops while PC reachable -> immediate PC stop (SC74). */
    s.noteLink(1, false, 3);
    WcCommand cmd = w.step(3, fb);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Aborted, (int)w.phase());
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop, (int)cmd.kind);
    TEST_ASSERT_EQUAL_UINT64(w.current().operation_id, cmd.operation_id);
}

static void test_uncertain_closure_inhibits(void)
{
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);

    w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000));

    Feedback fb;
    w.step(0, fb);
    fb.vc_open_ack = true;
    w.step(1, fb);
    w.step(2, fb); /* PcStart -> Delivering */

    /* PC reports terminal -> isolate; then VC becomes unreachable. */
    fb.pc_terminal = true;
    w.step(3, fb); /* -> Isolating, VcClose */
    s.noteLink(1, false, 4);
    w.step(4, fb);

    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Aborted, (int)w.phase());
    TEST_ASSERT_TRUE(w.isInhibited(0)); /* SC70: destination inhibited */
}

static void test_aborted_dose_never_resumes(void)
{
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);

    w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000));

    Feedback fb;
    w.step(0, fb);          /* VcOpen */
    fb.vc_open_ack = true;
    w.step(1, fb);          /* -> StartPc */
    w.step(2, fb);          /* PcStart -> Delivering */

    w.abort(3);             /* manual abort mid-delivery */
    WcCommand cmd = w.step(3, fb);
    /* Abort must stop the PC, not just flip to Idle (F01). */
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop, (int)cmd.kind);
    TEST_ASSERT_EQUAL_UINT64(w.current().operation_id, cmd.operation_id);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Aborting, (int)w.phase());

    /* PC terminal -> close the VC before terminating. */
    fb.pc_terminal = true;
    cmd = w.step(4, fb);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose, (int)cmd.kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Aborting, (int)w.phase());

    /* VC closed -> terminal Idle, no volume accounted, dose never resumes. */
    fb.vc_closed_ack = true;
    cmd = w.step(5, fb);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Idle, (int)w.phase());
    TEST_ASSERT_EQUAL_UINT64(0, w.volumeAccounted(0));
    TEST_ASSERT_FALSE(w.active());
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(6, fb).kind);
}

static void test_accounts_measured_not_requested(void)
{
    /* F11: a partial metered dose must be accounted as measured, never as the
     * requested volume. */
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    c.addDevice(2, DeviceRole::Pc, 200);
    c.arm(2);
    s.noteLink(2, true, 0);

    w.enqueue(request(0, 0 /* VC-less line */, 2, 5000, 10000000, 3000000));

    Feedback fb;
    w.step(0, fb); /* PrepareVc -> StartPc (no VC) */
    w.step(1, fb); /* StartPc -> Delivering (PcStart) */

    /* PC reports terminal having metered only half the requested dose. */
    fb.pc_terminal = true;
    fb.pc_dose_ul = 2500;
    fb.pc_dose_validity = IRR_VALIDITY_VALID;
    w.step(2, fb);

    TEST_ASSERT_EQUAL_UINT64(2500, w.volumeAccounted(0));
}

static void test_abort_all_cancels_queued_work(void)
{
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    c.addDevice(1, DeviceRole::Vc, 100);
    c.addDevice(3, DeviceRole::Vc, 101);
    c.addDevice(2, DeviceRole::Pc, 200);
    c.bindDestination(1, 0);
    c.bindDestination(3, 1);
    c.arm(1);
    c.arm(2);
    c.arm(3);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);
    s.noteLink(3, true, 0);

    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000)));
    TEST_ASSERT_TRUE(w.enqueue(request(1, 3, 2, 7000, 10000000, 3000000)));

    Feedback fb;
    w.step(0, fb);           /* VcOpen for destination 0 */
    fb.vc_open_ack = true;
    w.step(1, fb);           /* -> StartPc */
    w.step(2, fb);           /* PcStart -> Delivering */

    w.abortAll(3);           /* cancels the queued destination-1 request */
    fb.pc_terminal = true;
    w.step(3, fb);           /* PcStop */
    fb.vc_closed_ack = true;
    w.step(4, fb);           /* VcClose -> Idle */

    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Idle, (int)w.phase());
    /* The second request was cancelled: the coordinator never starts it. */
    WcCommand cmd = w.step(5, fb);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)cmd.kind);
    TEST_ASSERT_EQUAL_UINT64(0, w.volumeAccounted(1));
}

static void test_shared_pc_inhibition_scoped(void)
{
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    c.addDevice(1, DeviceRole::Vc, 100);
    c.addDevice(3, DeviceRole::Vc, 101);
    c.addDevice(2, DeviceRole::Pc, 200);
    c.bindDestination(1, 0);
    c.bindDestination(3, 1);
    c.arm(1);
    c.arm(2);
    c.arm(3);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);
    s.noteLink(3, true, 0);

    /* Two destinations share PC serial 2. */
    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000)));
    TEST_ASSERT_TRUE(w.enqueue(request(1, 3, 2, 5000, 10000000, 3000000)));

    /* Inhibiting one destination on a shared PC inhibits every destination on
     * that PC, not just the originating one (F43). */
    w.inhibitDestination(0);
    TEST_ASSERT_TRUE(w.isInhibited(0));
    TEST_ASSERT_TRUE(w.isInhibited(1));

    /* Explicit clear is per-destination. */
    w.clearInhibition(0);
    TEST_ASSERT_FALSE(w.isInhibited(0));
    TEST_ASSERT_TRUE(w.isInhibited(1));
    w.clearInhibition(1);
    TEST_ASSERT_FALSE(w.isInhibited(1));
}

static void test_replacement_preserves_history_requires_arm(void)
{
    CommissioningCoordinator c;
    c.addDevice(10, DeviceRole::Vc, 100);
    c.bindDestination(10, 0);
    c.arm(10);
    c.find(10)->lifetime_volume_ul = 123456;
    c.find(10)->lifetime_cycles = 7;

    TEST_ASSERT_TRUE(c.replaceDevice(10, 20, 101));

    const DeviceRecord *n = c.find(20);
    TEST_ASSERT_NOT_NULL(n);
    TEST_ASSERT_EQUAL_UINT64(123456, n->lifetime_volume_ul); /* preserved */
    TEST_ASSERT_EQUAL_UINT32(7, n->lifetime_cycles);         /* preserved */
    TEST_ASSERT_EQUAL_INT(0, n->destination);                /* same position */
    TEST_ASSERT_FALSE(n->armed);                             /* re-arm required */
    TEST_ASSERT_EQUAL_UINT32(0, n->revision);                /* calibration reset */

    /* The old identity is retired: unbound, disarmed, and no longer reachable,
     * so the shared destination does not fail topology validation (F34). */
    const DeviceRecord *o = c.find(10);
    TEST_ASSERT_NOT_NULL(o);
    TEST_ASSERT_EQUAL_INT(kNoDestination, o->destination);
    TEST_ASSERT_FALSE(o->armed);
    TEST_ASSERT_TRUE(c.validateTopology());
}

static void test_conflict_rejected(void)
{
    CommissioningCoordinator c;
    c.addDevice(10, DeviceRole::Vc, 100);
    c.addDevice(11, DeviceRole::Vc, 101);

    TEST_ASSERT_TRUE(c.bindDestination(10, 0));
    TEST_ASSERT_FALSE(c.bindDestination(11, 0)); /* duplicate destination */

    TEST_ASSERT_TRUE(c.validateTopology());

    /* Duplicate serial rejected. */
    TEST_ASSERT_FALSE(c.addDevice(10, DeviceRole::Pc, 200));
}

static void test_supervisor_reconnect_clears_link_only(void)
{
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    c.addDevice(1, DeviceRole::Vc, 100);

    s.noteLink(1, true, 0);
    s.markAckPending(1, true, 1);
    s.noteLink(1, false, 2);
    TEST_ASSERT_FALSE(s.reachable(1));
    TEST_ASSERT_FALSE(s.hasPendingAck(1)); /* cleared on loss */

    s.reconcileReconnect(1, 3);
    TEST_ASSERT_TRUE(s.reachable(1)); /* link cleared only */
}

#define OP_REGION 8192u
static uint8_t g_op_backing[OP_REGION];
static irr_media_t g_op_media;

static void reset_operation_media(void)
{
    memset(g_op_backing, 0xFF, sizeof(g_op_backing));
    irr_media_init(&g_op_media, IRR_MEDIA_FRAM, g_op_backing,
                   sizeof(g_op_backing), 1u);
}

static void recover_operation_store(irr_operation_store_t &store)
{
    irr_operation_store_init(&store, &g_op_media, 0u, OP_REGION);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&store));
    TEST_ASSERT_TRUE(store.ready);
}

static void test_unrecovered_store_rejects_admission(void)
{
    reset_operation_media();
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);

    irr_operation_store_t store;
    irr_operation_store_init(&store, &g_op_media, 0u, OP_REGION);
    w.attachOperationStore(&store);

    TEST_ASSERT_FALSE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000), 0));
    TEST_ASSERT_FALSE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000)));
    Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(0, fb).kind);
    TEST_ASSERT_FALSE(w.active());
}

static void test_durable_admission_and_intent_before_vc_open(void)
{
    reset_operation_media();
    irr_operation_store_t store;
    recover_operation_store(store);

    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    w.attachOperationStore(&store);
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);

    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000),
                               1000));
    TEST_ASSERT_EQUAL_UINT32(1u, irr_operation_store_active_count(&store));
    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&store, 1u, &entry));
    TEST_ASSERT_FALSE(entry.dispatch_intent);
    TEST_ASSERT_TRUE(entry.binding_known);
    TEST_ASSERT_EQUAL_UINT32(2u, entry.binding.pc_serial);
    TEST_ASSERT_EQUAL_UINT32(1u, entry.binding.vc_serial);
    TEST_ASSERT_EQUAL_UINT8(0u, entry.binding.physical_outlet);
    TEST_ASSERT_EQUAL_UINT64(0u, entry.view.reserved_ul); /* no fabricated budget */

    Feedback fb;
    WcCommand cmd = w.step(1000, fb);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)cmd.kind);
    TEST_ASSERT_EQUAL_UINT64(1u, w.current().operation_id);

    TEST_ASSERT_TRUE(irr_operation_store_get(&store, 1u, &entry));
    TEST_ASSERT_TRUE(entry.dispatch_intent);
    TEST_ASSERT_EQUAL_INT(IRR_OP_PHASE_OPENING, entry.view.phase);

    /* Reopen: the intent is durable, so recovery must not re-dispatch it. */
    irr_operation_store_t recovered;
    irr_operation_store_init(&recovered, &g_op_media, 0u, OP_REGION);
    TEST_ASSERT_EQUAL_UINT32(1u, irr_operation_store_recover(&recovered));
    TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, 1u, &entry));
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_RECOVERY_UNCERTAIN_AFTER_DISPATCH, entry.recovery);
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_ERR_STATE,
        irr_operation_store_dispatch_intent(&recovered, 1u,
                                            IRR_OP_PHASE_STARTING, 2000, NULL));
}

static void test_intent_failure_blocks_irreversible_command(void)
{
    reset_operation_media();
    irr_operation_store_t store;
    recover_operation_store(store);

    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    w.attachOperationStore(&store);
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);

    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000), 0));
    g_op_media.fault.fail_sync = true;

    Feedback fb;
    WcCommand cmd = w.step(0, fb);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)cmd.kind);
    TEST_ASSERT_FALSE(store.ready);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_STORAGE, store.status);
}

static void test_success_terminal_is_durable(void)
{
    reset_operation_media();
    irr_operation_store_t store;
    recover_operation_store(store);

    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    w.attachOperationStore(&store);
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);

    Harness h;
    h.init();
    h.pc_target_ul = 5000;
    h.pc_deadline = 10000000;
    h.pc_permit = 3000000;

    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000), 0));

    Feedback fb;
    irr_time_us now = 0;
    for (int i = 0; i < 100 && w.phase() != DeliveryPhase::Done; i++) {
        now = (irr_time_us)i * 1000;
        WcCommand cmd = w.step(now, fb);
        h.apply(cmd, now);
        fb = h.feedback(now);
    }
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Done, (int)w.phase());

    irr_operation_store_t recovered;
    irr_operation_store_init(&recovered, &g_op_media, 0u, OP_REGION);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&recovered));
    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, 1u, &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_SUCCESS, entry.view.outcome);
    TEST_ASSERT_EQUAL_UINT64(5000u, entry.view.common_meter_ul);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN,
                             entry.view.estimated_destination_ul);
    TEST_ASSERT_EQUAL_UINT64(0u, entry.view.uncertain_ul);
    TEST_ASSERT_EQUAL_INT(IRR_ISOLATION_HYDRAULIC,
                          entry.view.isolation_quality);
}

static void test_intermediate_meter_is_retained_without_claiming_finality(void)
{
    reset_operation_media();
    irr_operation_store_t store;
    recover_operation_store(store);

    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    w.attachOperationStore(&store);
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);

    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000), 0));

    Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)w.step(0, fb).kind);
    fb.vc_open_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(1, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart, (int)w.step(2, fb).kind);

    /* Observe the full meter total during delivery. */
    fb.pc_dose_ul = 5000;
    fb.pc_dose_validity = IRR_VALIDITY_VALID;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(3, fb).kind);

    /* Missing final feedback preserves the lower bound, not proof of a final total. */
    fb.pc_dose_complete = true;
    fb.pc_dose_ul = 0;
    fb.pc_dose_validity = IRR_VALIDITY_UNKNOWN;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop, (int)w.step(4, fb).kind);

    fb.pc_terminal = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose, (int)w.step(5, fb).kind);

    fb.vc_closed_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(6, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Done, (int)w.phase());
    TEST_ASSERT_EQUAL_UINT64(5000u, w.volumeAccounted(0));

    irr_operation_store_t recovered;
    irr_operation_store_init(&recovered, &g_op_media, 0u, OP_REGION);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&recovered));
    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, 1u, &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_UNCERTAIN, entry.view.outcome);
    TEST_ASSERT_EQUAL_UINT64(5000u, entry.view.common_meter_ul);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN,
                             entry.view.estimated_destination_ul);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN, entry.view.uncertain_ul);
    TEST_ASSERT_TRUE(irr_operation_store_recovery_required(&recovered));
}

static void test_abort_all_cancels_admitted_queue_durably(void)
{
    reset_operation_media();
    irr_operation_store_t store;
    recover_operation_store(store);

    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    w.attachOperationStore(&store);
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);

    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000), 0));
    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 7000, 10000000, 3000000), 0));
    w.abortAll(0);

    irr_operation_store_t recovered;
    irr_operation_store_init(&recovered, &g_op_media, 0u, OP_REGION);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&recovered));
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_active_count(&recovered));
    irr_operation_store_entry_t entry;
    for (irr_operation_id_t id = 1u; id <= 2u; id++) {
        TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, id, &entry));
        TEST_ASSERT_TRUE(entry.terminal_committed);
        TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_CANCELLED, entry.view.outcome);
    }
}

static void test_operation_scoped_stop_ignores_stale_id(void)
{
    reset_operation_media();
    irr_operation_store_t store;
    recover_operation_store(store);

    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    w.attachOperationStore(&store);
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);

    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000), 0));
    Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)w.step(0, fb).kind);
    fb.vc_open_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(1, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart, (int)w.step(2, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Delivering, (int)w.phase());
    TEST_ASSERT_EQUAL_UINT64(1u, w.current().operation_id);

    TEST_ASSERT_FALSE(w.stopOperation(99u, 3));
    TEST_ASSERT_FALSE(w.stopOperation(IRR_OPERATION_ID_NONE, 3));
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Delivering, (int)w.phase());
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(3, fb).kind);

    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&store, 1u, &entry));
    TEST_ASSERT_FALSE(entry.terminal_committed);
}

static void test_stop_active_preserves_unrelated_queue(void)
{
    reset_operation_media();
    irr_operation_store_t store;
    recover_operation_store(store);

    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    w.attachOperationStore(&store);
    commission_three(c);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);
    s.noteLink(3, true, 0);
    s.noteLink(5, true, 0);

    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000), 0));
    TEST_ASSERT_TRUE(w.enqueue(request(1, 3, 2, 7000, 10000000, 3000000), 0));

    Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)w.step(0, fb).kind);
    fb.vc_open_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(1, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart, (int)w.step(2, fb).kind);

    TEST_ASSERT_TRUE(w.stopOperation(1u, 3));
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Aborting, (int)w.phase());
    fb.pc_dose_ul = 1000; /* qualified partial draw, not fabricated zero */
    fb.pc_dose_validity = IRR_VALIDITY_VALID;

    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop, (int)w.step(3, fb).kind);
    fb.pc_terminal = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose, (int)w.step(4, fb).kind);
    fb.vc_closed_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(5, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Idle, (int)w.phase());

    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&store, 1u, &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_TRUE(irr_operation_store_get(&store, 2u, &entry));
    TEST_ASSERT_FALSE(entry.terminal_committed);

    WcCommand next = w.step(6, fb);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)next.kind);
    TEST_ASSERT_EQUAL_UINT32(3u, next.serial);
    TEST_ASSERT_EQUAL_UINT64(2u, w.current().operation_id);
}

static void test_stop_queued_preserves_active_and_other_queue(void)
{
    reset_operation_media();
    irr_operation_store_t store;
    recover_operation_store(store);

    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    w.attachOperationStore(&store);
    commission_three(c);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);
    s.noteLink(3, true, 0);
    s.noteLink(5, true, 0);

    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000), 0));
    TEST_ASSERT_TRUE(w.enqueue(request(1, 3, 2, 7000, 10000000, 3000000), 0));
    TEST_ASSERT_TRUE(w.enqueue(request(2, 5, 2, 9000, 10000000, 3000000), 0));

    Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)w.step(0, fb).kind);
    fb.vc_open_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(1, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart, (int)w.step(2, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Delivering, (int)w.phase());

    /* Cancel only queued operation 2; the active operation and operation 3
     * remain live and in FIFO order. */
    TEST_ASSERT_TRUE(w.stopOperation(2u, 3));
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Delivering, (int)w.phase());
    TEST_ASSERT_EQUAL_UINT64(1u, w.current().operation_id);

    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&store, 1u, &entry));
    TEST_ASSERT_FALSE(entry.terminal_committed);
    TEST_ASSERT_TRUE(irr_operation_store_get(&store, 2u, &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_CANCELLED, entry.view.outcome);
    TEST_ASSERT_TRUE(irr_operation_store_get(&store, 3u, &entry));
    TEST_ASSERT_FALSE(entry.terminal_committed);

    fb.pc_dose_complete = true;
    fb.pc_dose_ul = 5000;
    fb.pc_dose_validity = IRR_VALIDITY_VALID;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop, (int)w.step(4, fb).kind);
    fb.pc_terminal = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose, (int)w.step(5, fb).kind);
    fb.vc_closed_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(6, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Done, (int)w.phase());
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(7, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Idle, (int)w.phase());

    WcCommand next = w.step(8, fb);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)next.kind);
    TEST_ASSERT_EQUAL_UINT32(5u, next.serial);
    TEST_ASSERT_EQUAL_UINT64(3u, w.current().operation_id);
}

static void test_stop_queued_terminal_failure_fences_admission(void)
{
    reset_operation_media();
    irr_operation_store_t store;
    recover_operation_store(store);

    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    w.attachOperationStore(&store);
    commission_three(c);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);
    s.noteLink(3, true, 0);
    s.noteLink(5, true, 0);

    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000), 0));
    TEST_ASSERT_TRUE(w.enqueue(request(1, 3, 2, 7000, 10000000, 3000000), 0));

    Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)w.step(0, fb).kind);
    fb.vc_open_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(1, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart, (int)w.step(2, fb).kind);

    g_op_media.fault.fail_sync = true;
    TEST_ASSERT_FALSE(w.stopOperation(2u, 3));
    TEST_ASSERT_FALSE(store.ready);
    TEST_ASSERT_FALSE(w.enqueue(request(2, 5, 2, 9000, 10000000, 3000000), 3));
}

static void test_stop_queued_with_unready_store_fails_closed(void)
{
    reset_operation_media();
    irr_operation_store_t store;
    recover_operation_store(store);

    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    w.attachOperationStore(&store);
    commission_three(c);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);
    s.noteLink(3, true, 0);
    s.noteLink(5, true, 0);

    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000), 0));
    TEST_ASSERT_TRUE(w.enqueue(request(1, 3, 2, 7000, 10000000, 3000000), 0));

    Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)w.step(0, fb).kind);
    fb.vc_open_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(1, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart, (int)w.step(2, fb).kind);

    /* The durable store is no longer a valid terminal authority: removing the
     * queued entry without a CANCELLED record would lose the outcome. */
    store.ready = false;
    TEST_ASSERT_FALSE(w.stopOperation(2u, 3));
    TEST_ASSERT_FALSE(w.enqueue(request(2, 5, 2, 9000, 10000000, 3000000), 3));
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Delivering, (int)w.phase());
    TEST_ASSERT_EQUAL_UINT64(1u, w.current().operation_id);
}

static void test_stop_active_with_unready_store_still_issues_safe_stop(void)
{
    reset_operation_media();
    irr_operation_store_t store;
    recover_operation_store(store);

    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    w.attachOperationStore(&store);
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);

    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000), 0));
    Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)w.step(0, fb).kind);
    fb.vc_open_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(1, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart, (int)w.step(2, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Delivering, (int)w.phase());

    store.ready = false;
    /* True means the request was accepted, not that terminal durability
     * succeeded. The pump stop and valve close still run. */
    TEST_ASSERT_TRUE(w.stopOperation(1u, 3));
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Aborting, (int)w.phase());
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop, (int)w.step(3, fb).kind);
    fb.pc_terminal = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose, (int)w.step(4, fb).kind);
    fb.vc_closed_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(5, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Idle, (int)w.phase());

    /* The terminal record could not be written, so admission stays fenced. */
    TEST_ASSERT_FALSE(store.ready);
    TEST_ASSERT_FALSE(w.enqueue(request(0, 1, 2, 9000, 10000000, 3000000), 6));
}

static void test_queued_request_revalidates_inhibition_before_vc_open(void)
{
    reset_operation_media();
    irr_operation_store_t store;
    recover_operation_store(store);

    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    w.attachOperationStore(&store);
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);

    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000), 0));
    w.inhibitDestination(0);

    Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(0, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Aborted, (int)w.phase());
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None,
                          (int)w.step(1000, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Idle, (int)w.phase());

    irr_operation_store_t recovered;
    irr_operation_store_init(&recovered, &g_op_media, 0u, OP_REGION);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&recovered));
    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, 1u, &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_FALSE(entry.dispatch_intent);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_CANCELLED, entry.view.outcome);
}

static void test_inhibition_after_vc_open_blocks_pc_start(void)
{
    reset_operation_media();
    irr_operation_store_t store;
    recover_operation_store(store);

    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    w.attachOperationStore(&store);
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);

    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000), 0));

    Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)w.step(0, fb).kind);
    fb.vc_open_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(1, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::StartPc, (int)w.phase());

    w.inhibitDestination(0);
    WcCommand cmd = w.step(2, fb);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose, (int)cmd.kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Aborting, (int)w.phase());
    fb.vc_closed_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(3, fb).kind);

    irr_operation_store_t recovered;
    irr_operation_store_init(&recovered, &g_op_media, 0u, OP_REGION);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&recovered));
    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, 1u, &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_UNCERTAIN, entry.view.outcome);
}

static void test_ambiguous_pc_terminal_is_not_success(void)
{
    reset_operation_media();
    irr_operation_store_t store;
    recover_operation_store(store);

    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    w.attachOperationStore(&store);
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);

    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000), 0));

    Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)w.step(0, fb).kind);
    fb.vc_open_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(1, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart, (int)w.step(2, fb).kind);

    /* Terminal without a completion report: early fault/stop is possible. */
    fb.pc_terminal = true;
    fb.pc_dose_complete = false;
    fb.pc_dose_ul = 2500;
    fb.pc_dose_validity = IRR_VALIDITY_VALID;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose, (int)w.step(3, fb).kind);
    fb.vc_closed_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(4, fb).kind);

    irr_operation_store_t recovered;
    irr_operation_store_init(&recovered, &g_op_media, 0u, OP_REGION);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&recovered));
    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, 1u, &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_UNCERTAIN, entry.view.outcome);
    TEST_ASSERT_EQUAL_UINT64(2500u, entry.view.common_meter_ul);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN,
                             entry.view.estimated_destination_ul);
    TEST_ASSERT_EQUAL_UINT64(0u, entry.view.uncertain_ul);
}

static void test_terminal_commit_full_fences_admission_and_queue(void)
{
    uint8_t backing[280]; /* 2 * 110-byte ADMIT + 33-byte intent; no 60-byte result */
    memset(backing, 0xFF, sizeof(backing));
    irr_media_t media;
    irr_media_init(&media, IRR_MEDIA_FRAM, backing, sizeof(backing), 1u);

    irr_operation_store_t store;
    irr_operation_store_init(&store, &media, 0u, (uint32_t)sizeof(backing));
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&store));
    TEST_ASSERT_TRUE(store.ready);

    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    w.attachOperationStore(&store);
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);

    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000), 0));
    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 7000, 10000000, 3000000), 0));

    Harness h;
    h.init();
    h.pc_target_ul = 5000;
    h.pc_deadline = 10000000;
    h.pc_permit = 3000000;

    Feedback fb;
    irr_time_us now = 0;
    for (int i = 0; i < 100 && w.phase() != DeliveryPhase::Done; i++) {
        now = (irr_time_us)i * 1000;
        WcCommand cmd = w.step(now, fb);
        h.apply(cmd, now);
        fb = h.feedback(now);
    }
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Done, (int)w.phase());
    TEST_ASSERT_FALSE(store.ready);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_FULL, store.status);

    /* Further admission is fenced and the queued operation never starts. */
    TEST_ASSERT_FALSE(w.enqueue(request(0, 1, 2, 9000, 10000000, 3000000),
                                now));
    (void)w.step(now, fb);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Idle, (int)w.phase());
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(now, fb).kind);
    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&store, 2u, &entry));
    TEST_ASSERT_FALSE(entry.dispatch_intent);
    TEST_ASSERT_FALSE(entry.terminal_committed);

    irr_operation_store_t recovered;
    irr_operation_store_init(&recovered, &media, 0u, (uint32_t)sizeof(backing));
    TEST_ASSERT_EQUAL_UINT32(2u, irr_operation_store_recover(&recovered));
    TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, 1u, &entry));
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_RECOVERY_UNCERTAIN_AFTER_DISPATCH, entry.recovery);
    TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, 2u, &entry));
    TEST_ASSERT_EQUAL_INT(
        IRR_OPERATION_STORE_RECOVERY_CANCELLED_BEFORE_DISPATCH, entry.recovery);
}

static void test_cancel_terminal_failure_fences_queue(void)
{
    reset_operation_media();
    irr_operation_store_t store;
    recover_operation_store(store);

    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    w.attachOperationStore(&store);
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);

    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000), 0));
    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 7000, 10000000, 3000000), 0));

    g_op_media.fault.fail_sync = true;
    w.abort(0);
    TEST_ASSERT_FALSE(store.ready);
    TEST_ASSERT_FALSE(w.enqueue(request(0, 1, 2, 9000, 10000000, 3000000), 0));

    Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(0, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Idle, (int)w.phase());
}

static void test_abort_with_lost_pc_link_closes_vc_and_records_uncertain(void)
{
    reset_operation_media();
    irr_operation_store_t store;
    recover_operation_store(store);

    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    w.attachOperationStore(&store);
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);

    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000), 0));
    Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)w.step(0, fb).kind);
    fb.vc_open_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(1, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart, (int)w.step(2, fb).kind);

    /* The PC link is gone, so pc_terminal can never arrive. Abort must still
     * isolate the VC and commit a terminal result. */
    s.noteLink(2, false, 3);
    w.abort(3);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose, (int)w.step(3, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Aborting, (int)w.phase());

    fb.vc_closed_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(4, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Idle, (int)w.phase());

    irr_operation_store_t recovered;
    irr_operation_store_init(&recovered, &g_op_media, 0u, OP_REGION);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&recovered));
    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, 1u, &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_UNCERTAIN, entry.view.outcome);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN,
                             entry.view.common_meter_ul);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN,
                             entry.view.estimated_destination_ul);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN,
                             entry.view.uncertain_ul);
}

static void test_abort_pc_terminal_timeout_still_closes_vc(void)
{
    reset_operation_media();
    irr_operation_store_t store;
    recover_operation_store(store);

    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    w.attachOperationStore(&store);
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);

    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000), 0));

    Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)w.step(0, fb).kind);
    fb.vc_open_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(1, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart, (int)w.step(2, fb).kind);

    w.abort(3);
    /* The PC stays reachable but never confirms terminal: STOP is retried only
     * within the bounded stop plus communication budget, then VC close runs. */
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop, (int)w.step(3, fb).kind);
    TEST_ASSERT_EQUAL_INT(
        (int)WcCmdKind::PcStop,
        (int)w.step(3 + WateringCoordinator::kPcTerminalTimeoutUs - 1, fb).kind);
    TEST_ASSERT_EQUAL_INT(
        (int)WcCmdKind::VcClose,
        (int)w.step(3 + WateringCoordinator::kPcTerminalTimeoutUs, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Aborting, (int)w.phase());

    fb.vc_closed_ack = true;
    TEST_ASSERT_EQUAL_INT(
        (int)WcCmdKind::None,
        (int)w.step(3 + WateringCoordinator::kPcTerminalTimeoutUs + 1, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Idle, (int)w.phase());
    /* The timeout means the pump stop is unknown; keep the shared PC scope
     * inhibited. A confirmed valve close still records hydraulic isolation. */
    TEST_ASSERT_TRUE(w.isInhibited(0));

    irr_operation_store_t recovered;
    irr_operation_store_init(&recovered, &g_op_media, 0u, OP_REGION);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&recovered));
    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, 1u, &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_UNCERTAIN, entry.view.outcome);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN,
                             entry.view.common_meter_ul);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN,
                             entry.view.estimated_destination_ul);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN,
                             entry.view.uncertain_ul);
    TEST_ASSERT_EQUAL_INT(IRR_ISOLATION_HYDRAULIC,
                          entry.view.isolation_quality);
}

static void test_stop_requested_terminal_timeout_is_uncertain_not_success(void)
{
    reset_operation_media();
    irr_operation_store_t store;
    recover_operation_store(store);

    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    w.attachOperationStore(&store);
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);

    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000), 0));

    Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)w.step(0, fb).kind);
    fb.vc_open_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(1, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart, (int)w.step(2, fb).kind);

    fb.pc_dose_complete = true;
    fb.pc_dose_ul = 5000;
    fb.pc_dose_validity = IRR_VALIDITY_VALID;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop, (int)w.step(3, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::StopRequested, (int)w.phase());

    /* Terminal feedback never arrives even though the PC link is up. */
    fb.pc_dose_complete = true;
    const irr_time_us stop_t0 = 3; /* timeout starts at the actual STOP command */
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop,
                          (int)w.step(stop_t0 + 1, fb).kind);
    TEST_ASSERT_EQUAL_INT(
        (int)WcCmdKind::PcStop,
        (int)w.step(stop_t0 + WateringCoordinator::kPcTerminalTimeoutUs - 1,
                    fb).kind);
    TEST_ASSERT_EQUAL_INT(
        (int)WcCmdKind::VcClose,
        (int)w.step(stop_t0 + WateringCoordinator::kPcTerminalTimeoutUs,
                    fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Isolating, (int)w.phase());

    fb.vc_closed_ack = true;
    TEST_ASSERT_EQUAL_INT(
        (int)WcCmdKind::None,
        (int)w.step(stop_t0 + WateringCoordinator::kPcTerminalTimeoutUs + 1,
                    fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Done, (int)w.phase());
    TEST_ASSERT_EQUAL_UINT64(5000, w.volumeAccounted(0));

    /* Unconfirmed pump stop must not be recorded as a successful dose. */
    irr_operation_store_t recovered;
    irr_operation_store_init(&recovered, &g_op_media, 0u, OP_REGION);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&recovered));
    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, 1u, &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_UNCERTAIN, entry.view.outcome);
    TEST_ASSERT_EQUAL_UINT64(5000u, entry.view.common_meter_ul);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN,
                             entry.view.estimated_destination_ul);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN,
                             entry.view.uncertain_ul);
    /* The VC did confirm closed, so isolation is hydraulically established even
     * though the unconfirmed pump stop keeps the overall outcome uncertain. */
    TEST_ASSERT_EQUAL_INT(IRR_ISOLATION_HYDRAULIC,
                          entry.view.isolation_quality);
}

static void test_isolation_close_timeout_inhibits_uncertain(void)
{
    reset_operation_media();
    irr_operation_store_t store;
    recover_operation_store(store);

    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    w.attachOperationStore(&store);
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);

    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000), 0));

    Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)w.step(0, fb).kind);
    fb.vc_open_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(1, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart, (int)w.step(2, fb).kind);

    /* Dose complete and pump terminal confirmed, so only isolation is left. */
    fb.pc_dose_complete = true;
    fb.pc_dose_ul = 5000;
    fb.pc_dose_validity = IRR_VALIDITY_VALID;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop, (int)w.step(3, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::StopRequested, (int)w.phase());

    /* PC terminal -> isolate; the VC link stays up but never confirms closed. */
    fb.pc_terminal = true;
    const irr_time_us close_t0 = 4;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose,
                          (int)w.step(close_t0, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Isolating, (int)w.phase());
    TEST_ASSERT_EQUAL_INT(
        (int)WcCmdKind::VcClose,
        (int)w.step(close_t0 + WateringCoordinator::kVcCloseTimeoutUs - 1,
                    fb).kind);

    /* Bounded wait expires: closure is uncertain, the destination is inhibited
     * and the coordinator does not stay stuck retrying VcClose forever. Even a
     * completed dose and confirmed pump stop cannot make this a success. */
    TEST_ASSERT_EQUAL_INT(
        (int)WcCmdKind::None,
        (int)w.step(close_t0 + WateringCoordinator::kVcCloseTimeoutUs, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Aborted, (int)w.phase());
    TEST_ASSERT_TRUE(w.isInhibited(0));

    TEST_ASSERT_EQUAL_INT(
        (int)WcCmdKind::None,
        (int)w.step(close_t0 + WateringCoordinator::kVcCloseTimeoutUs + 1,
                    fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Idle, (int)w.phase());

    irr_operation_store_t recovered;
    irr_operation_store_init(&recovered, &g_op_media, 0u, OP_REGION);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&recovered));
    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, 1u, &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_UNCERTAIN, entry.view.outcome);
    TEST_ASSERT_EQUAL_UINT64(5000u, entry.view.common_meter_ul);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN,
                             entry.view.estimated_destination_ul);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN,
                             entry.view.uncertain_ul);
    TEST_ASSERT_EQUAL_INT(IRR_ISOLATION_NONE, entry.view.isolation_quality);
}

static void test_abort_close_timeout_inhibits_uncertain(void)
{
    reset_operation_media();
    irr_operation_store_t store;
    recover_operation_store(store);

    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    w.attachOperationStore(&store);
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);

    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000), 0));

    Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)w.step(0, fb).kind);
    fb.vc_open_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(1, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart, (int)w.step(2, fb).kind);

    /* Abort with the PC already terminal: go straight to VC close. */
    fb.pc_terminal = true;
    w.abort(3);
    const irr_time_us close_t0 = 3;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose,
                          (int)w.step(close_t0, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Aborting, (int)w.phase());
    TEST_ASSERT_EQUAL_INT(
        (int)WcCmdKind::VcClose,
        (int)w.step(close_t0 + WateringCoordinator::kVcCloseTimeoutUs - 1,
                    fb).kind);

    TEST_ASSERT_EQUAL_INT(
        (int)WcCmdKind::None,
        (int)w.step(close_t0 + WateringCoordinator::kVcCloseTimeoutUs, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Aborted, (int)w.phase());
    TEST_ASSERT_TRUE(w.isInhibited(0));

    TEST_ASSERT_EQUAL_INT(
        (int)WcCmdKind::None,
        (int)w.step(close_t0 + WateringCoordinator::kVcCloseTimeoutUs + 1,
                    fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Idle, (int)w.phase());

    irr_operation_store_t recovered;
    irr_operation_store_init(&recovered, &g_op_media, 0u, OP_REGION);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&recovered));
    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, 1u, &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_UNCERTAIN, entry.view.outcome);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN,
                             entry.view.common_meter_ul);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN,
                             entry.view.estimated_destination_ul);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN,
                             entry.view.uncertain_ul);
    TEST_ASSERT_EQUAL_INT(IRR_ISOLATION_NONE, entry.view.isolation_quality);
}

static void test_pc_loss_abort_waits_for_vc_close_before_terminal(void)
{
    reset_operation_media();
    irr_operation_store_t store;
    recover_operation_store(store);

    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    w.attachOperationStore(&store);
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);

    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000), 0));

    Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)w.step(0, fb).kind);
    fb.vc_open_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(1, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart, (int)w.step(2, fb).kind);

    /* PC link loss selects Aborted. The terminal record must wait until the
     * ordered VC close is acknowledged, not jump to Idle on the next tick. */
    s.noteLink(2, false, 3);
    WcCommand cmd = w.step(3, fb);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose, (int)cmd.kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Aborted, (int)w.phase());

    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&store, 1u, &entry));
    TEST_ASSERT_FALSE(entry.terminal_committed);

    fb.pc_dose_ul = 4321;
    fb.pc_dose_validity = IRR_VALIDITY_VALID;
    cmd = w.step(4, fb);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose, (int)cmd.kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Aborted, (int)w.phase());
    TEST_ASSERT_TRUE(irr_operation_store_get(&store, 1u, &entry));
    TEST_ASSERT_FALSE(entry.terminal_committed);

    fb.vc_closed_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(5, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Idle, (int)w.phase());
    /* The PC link was lost, so its stop was never confirmed. Valve closure
     * alone must not allow further work on that shared PC scope. The measured
     * dose observed during the abort is retained. */
    TEST_ASSERT_TRUE(w.isInhibited(0));
    TEST_ASSERT_EQUAL_UINT64(4321u, w.volumeAccounted(0));

    irr_operation_store_t recovered;
    irr_operation_store_init(&recovered, &g_op_media, 0u, OP_REGION);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&recovered));
    TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, 1u, &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_UNCERTAIN, entry.view.outcome);
    TEST_ASSERT_EQUAL_UINT64(4321u, entry.view.common_meter_ul);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN,
                             entry.view.estimated_destination_ul);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN,
                             entry.view.uncertain_ul);
    TEST_ASSERT_EQUAL_INT(IRR_ISOLATION_HYDRAULIC,
                          entry.view.isolation_quality);
}

static void test_vc_loss_abort_waits_for_bounded_pc_stop(void)
{
    reset_operation_media();
    irr_operation_store_t store;
    recover_operation_store(store);

    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    w.attachOperationStore(&store);
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);

    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000), 0));

    Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)w.step(0, fb).kind);
    fb.vc_open_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(1, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart, (int)w.step(2, fb).kind);

    /* VC loss (PC still reachable) selects Aborted and orders a PC stop. The
     * terminal record must wait for stop confirmation or the bounded timeout. */
    s.noteLink(1, false, 3);
    const irr_time_us stop_t0 = 3;
    WcCommand cmd = w.step(stop_t0, fb);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop, (int)cmd.kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Aborted, (int)w.phase());

    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&store, 1u, &entry));
    TEST_ASSERT_FALSE(entry.terminal_committed);

    cmd = w.step(stop_t0 + WateringCoordinator::kPcTerminalTimeoutUs - 1, fb);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop, (int)cmd.kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Aborted, (int)w.phase());
    TEST_ASSERT_TRUE(irr_operation_store_get(&store, 1u, &entry));
    TEST_ASSERT_FALSE(entry.terminal_committed);

    /* Timeout does not leave the coordinator stuck waiting for a pump that
     * never confirms; it proceeds to close isolation and records uncertainty. */
    cmd = w.step(stop_t0 + WateringCoordinator::kPcTerminalTimeoutUs, fb);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)cmd.kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Idle, (int)w.phase());
    TEST_ASSERT_TRUE(w.isInhibited(0));

    irr_operation_store_t recovered;
    irr_operation_store_init(&recovered, &g_op_media, 0u, OP_REGION);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&recovered));
    TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, 1u, &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_UNCERTAIN, entry.view.outcome);
    TEST_ASSERT_EQUAL_INT(IRR_ISOLATION_NONE, entry.view.isolation_quality);
}

static void test_pc_loss_abort_vc_close_timeout_inhibits_uncertain(void)
{
    reset_operation_media();
    irr_operation_store_t store;
    recover_operation_store(store);

    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    w.attachOperationStore(&store);
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);

    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000), 0));

    Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)w.step(0, fb).kind);
    fb.vc_open_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(1, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart, (int)w.step(2, fb).kind);

    s.noteLink(2, false, 3);
    const irr_time_us close_t0 = 3;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose,
                          (int)w.step(close_t0, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Aborted, (int)w.phase());

    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&store, 1u, &entry));
    TEST_ASSERT_FALSE(entry.terminal_committed);

    /* The VC link stays up but never confirms closed. The abort wait is bounded;
     * after expiry the destination is inhibited and no isolation is claimed. */
    TEST_ASSERT_EQUAL_INT(
        (int)WcCmdKind::VcClose,
        (int)w.step(close_t0 + WateringCoordinator::kVcCloseTimeoutUs - 1,
                    fb).kind);
    TEST_ASSERT_EQUAL_INT(
        (int)WcCmdKind::None,
        (int)w.step(close_t0 + WateringCoordinator::kVcCloseTimeoutUs, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Idle, (int)w.phase());
    TEST_ASSERT_TRUE(w.isInhibited(0));

    irr_operation_store_t recovered;
    irr_operation_store_init(&recovered, &g_op_media, 0u, OP_REGION);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&recovered));
    TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, 1u, &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_UNCERTAIN, entry.view.outcome);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN,
                             entry.view.common_meter_ul);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN,
                             entry.view.estimated_destination_ul);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN,
                             entry.view.uncertain_ul);
    TEST_ASSERT_EQUAL_INT(IRR_ISOLATION_NONE, entry.view.isolation_quality);
}

static void test_abort_stale_closed_ack_still_issues_vc_close(void)
{
    reset_operation_media();
    irr_operation_store_t store;
    recover_operation_store(store);

    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    w.attachOperationStore(&store);
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);

    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000), 0));

    Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)w.step(0, fb).kind);

    /* The VC has not acknowledged the open yet, so this closed feedback is from
     * before the close command. It must not be accepted as confirmation. */
    fb.vc_closed_ack = true;
    w.abort(1);
    WcCommand cmd = w.step(1, fb);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose, (int)cmd.kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Aborting, (int)w.phase());

    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&store, 1u, &entry));
    TEST_ASSERT_FALSE(entry.terminal_committed);

    fb.vc_closed_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(2, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Idle, (int)w.phase());

    irr_operation_store_t recovered;
    irr_operation_store_init(&recovered, &g_op_media, 0u, OP_REGION);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&recovered));
    TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, 1u, &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_UNCERTAIN, entry.view.outcome);
    TEST_ASSERT_EQUAL_INT(IRR_ISOLATION_HYDRAULIC,
                          entry.view.isolation_quality);
}

static void test_await_vc_ack_deadline_aborts_and_closes(void)
{
    reset_operation_media();
    irr_operation_store_t store;
    recover_operation_store(store);

    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    w.attachOperationStore(&store);
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);

    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 500, 3000000), 0));

    Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)w.step(0, fb).kind);

    /* No open acknowledgement arrives before the operation deadline. The VC was
     * opened, so it must be closed rather than waiting indefinitely. */
    WcCommand cmd = w.step(500, fb);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose, (int)cmd.kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Aborting, (int)w.phase());

    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&store, 1u, &entry));
    TEST_ASSERT_FALSE(entry.terminal_committed);

    fb.vc_closed_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(501, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Idle, (int)w.phase());
    TEST_ASSERT_EQUAL_UINT64(0u, w.volumeAccounted(0));

    irr_operation_store_t recovered;
    irr_operation_store_init(&recovered, &g_op_media, 0u, OP_REGION);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&recovered));
    TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, 1u, &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_UNCERTAIN, entry.view.outcome);
    TEST_ASSERT_EQUAL_INT(IRR_ISOLATION_HYDRAULIC,
                          entry.view.isolation_quality);
}

static void test_abort_preserves_measured_dose(void)
{
    reset_operation_media();
    irr_operation_store_t store;
    recover_operation_store(store);

    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    w.attachOperationStore(&store);
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);

    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000), 0));

    Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)w.step(0, fb).kind);
    fb.vc_open_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(1, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart, (int)w.step(2, fb).kind);

    w.abort(3);
    fb.pc_dose_ul = 1234;
    fb.pc_dose_validity = IRR_VALIDITY_VALID;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop, (int)w.step(3, fb).kind);

    fb.pc_terminal = true;
    fb.pc_dose_ul = 1234;
    fb.pc_dose_validity = IRR_VALIDITY_VALID;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose, (int)w.step(4, fb).kind);

    fb.vc_closed_ack = true;
    fb.pc_dose_ul = 1234;
    fb.pc_dose_validity = IRR_VALIDITY_VALID;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(5, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Idle, (int)w.phase());

    /* The partial metered dose observed during abort must not be discarded. */
    TEST_ASSERT_EQUAL_UINT64(1234u, w.volumeAccounted(0));

    irr_operation_store_t recovered;
    irr_operation_store_init(&recovered, &g_op_media, 0u, OP_REGION);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&recovered));
    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, 1u, &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_UNCERTAIN, entry.view.outcome);
    TEST_ASSERT_EQUAL_UINT64(1234u, entry.view.common_meter_ul);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN,
                             entry.view.estimated_destination_ul);
    TEST_ASSERT_EQUAL_UINT64(0u, entry.view.uncertain_ul);
    TEST_ASSERT_EQUAL_INT(IRR_ISOLATION_HYDRAULIC,
                          entry.view.isolation_quality);
}

static void test_unconfirmed_pc_stop_inhibits_shared_pc_scope(void)
{
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    c.addDevice(1, DeviceRole::Vc, 100);
    c.addDevice(3, DeviceRole::Vc, 101);
    c.addDevice(4, DeviceRole::Vc, 102);
    c.addDevice(2, DeviceRole::Pc, 200);
    c.bindDestination(1, 0);
    c.bindDestination(3, 1);
    c.bindDestination(4, 2);
    c.arm(1);
    c.arm(2);
    c.arm(3);
    c.arm(4);
    s.noteLink(1, true, 0);
    s.noteLink(3, true, 0);
    s.noteLink(4, true, 0);
    s.noteLink(2, true, 0);

    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000)));
    TEST_ASSERT_TRUE(w.enqueue(request(1, 3, 2, 7000, 10000000, 3000000)));

    Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)w.step(0, fb).kind);
    fb.vc_open_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(1, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart, (int)w.step(2, fb).kind);

    /* The PC stays reachable but never confirms terminal. After the bounded
     * stop timeout, valve closure alone must not permit work on the same PC. */
    w.abort(3);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop, (int)w.step(3, fb).kind);
    const irr_time_us close_t0 = 3 + WateringCoordinator::kPcTerminalTimeoutUs;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose,
                          (int)w.step(close_t0, fb).kind);

    fb.vc_closed_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None,
                          (int)w.step(close_t0 + 1, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Idle, (int)w.phase());

    TEST_ASSERT_TRUE(w.isInhibited(0));
    TEST_ASSERT_TRUE(w.isInhibited(1)); /* same PC scope */
    TEST_ASSERT_EQUAL_UINT64(0u, w.volumeAccounted(1));
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None,
                          (int)w.step(close_t0 + 2, fb).kind);
    /* A destination not previously seen on this PC must also be refused. */
    TEST_ASSERT_FALSE(w.enqueue(request(2, 4, 2, 3000, 10000000, 3000000)));
}

static void test_unreachable_vc_ack_is_not_isolation(void)
{
    reset_operation_media();
    irr_operation_store_t store;
    recover_operation_store(store);

    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    w.attachOperationStore(&store);
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);

    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000), 0));

    Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)w.step(0, fb).kind);
    fb.vc_open_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(1, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart, (int)w.step(2, fb).kind);

    fb.pc_terminal = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose, (int)w.step(3, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Isolating, (int)w.phase());

    /* The closed feedback is stale: it cannot be trusted once the VC link is
     * down, even though a close command was previously issued. */
    s.noteLink(1, false, 4);
    fb.vc_closed_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(4, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Aborted, (int)w.phase());
    TEST_ASSERT_TRUE(w.isInhibited(0));

    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(5, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Idle, (int)w.phase());

    irr_operation_store_t recovered;
    irr_operation_store_init(&recovered, &g_op_media, 0u, OP_REGION);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&recovered));
    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, 1u, &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_UNCERTAIN, entry.view.outcome);
    TEST_ASSERT_EQUAL_INT(IRR_ISOLATION_NONE, entry.view.isolation_quality);
}


static void test_invalid_or_unknown_pc_dose_is_not_accounted(void)
{
    reset_operation_media();
    irr_operation_store_t store;
    recover_operation_store(store);

    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    w.attachOperationStore(&store);
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);

    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000), 0));

    Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)w.step(0, fb).kind);
    fb.vc_open_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(1000, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart,
                          (int)w.step(2000, fb).kind);

    /* The PC claims completion but its flow path is not qualified: the dose
     * must not be turned into a zero/valid measurement. */
    fb.pc_dose_complete = true;
    fb.pc_dose_ul = 5000;
    fb.pc_dose_validity = IRR_VALIDITY_INVALID;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop,
                          (int)w.step(3000, fb).kind);

    /* The unknown sentinel is never a measurement, even if mislabeled VALID. */
    fb.pc_terminal = true;
    fb.pc_dose_ul = IRR_OPERATION_VOLUME_UNKNOWN;
    fb.pc_dose_validity = IRR_VALIDITY_VALID;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose,
                          (int)w.step(4000, fb).kind);
    fb.vc_closed_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(5000, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Done, (int)w.phase());
    TEST_ASSERT_EQUAL_UINT64(0u, w.volumeAccounted(0));

    irr_operation_store_t recovered;
    irr_operation_store_init(&recovered, &g_op_media, 0u, OP_REGION);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&recovered));
    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, 1u, &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_UNCERTAIN, entry.view.outcome);
    TEST_ASSERT_TRUE(irr_operation_store_recovery_required(&recovered));
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN,
                             entry.view.common_meter_ul);
}


static void test_pc_fault_with_dose_complete_is_not_success(void)
{
    reset_operation_media();
    irr_operation_store_t store;
    recover_operation_store(store);

    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    w.attachOperationStore(&store);
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);

    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000), 0));

    Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)w.step(0, fb).kind);
    fb.vc_open_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(1000, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart,
                          (int)w.step(2000, fb).kind);

    fb.pc_dose_ul = 5000;
    fb.pc_dose_validity = IRR_VALIDITY_VALID;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(2500, fb).kind);

    /* A fault is terminal evidence even if the same report claims a completed
     * dose. It must never be converted into SUCCESS. */
    fb.pc_fault = true;
    fb.pc_terminal = true;
    fb.pc_dose_complete = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose,
                          (int)w.step(3000, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Isolating,
                          (int)w.phase());

    fb = Feedback{};
    fb.vc_closed_ack = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(4000, fb).kind);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Done, (int)w.phase());

    irr_operation_store_t recovered;
    irr_operation_store_init(&recovered, &g_op_media, 0u, OP_REGION);
    TEST_ASSERT_EQUAL_UINT32(0u, irr_operation_store_recover(&recovered));
    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&recovered, 1u, &entry));
    TEST_ASSERT_TRUE(entry.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_UNCERTAIN, entry.view.outcome);
    TEST_ASSERT_EQUAL_UINT64(5000u, entry.view.common_meter_ul);
}

static void test_durable_admission_requires_commissioned_zone_binding(void)
{
    reset_operation_media();
    irr_operation_store_t store;
    recover_operation_store(store);
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    w.attachOperationStore(&store);
    TEST_ASSERT_TRUE(c.addDevice(1, DeviceRole::Vc, 100));
    TEST_ASSERT_TRUE(c.addDevice(2, DeviceRole::Pc, 200));
    TEST_ASSERT_TRUE(c.addDevice(3, DeviceRole::Vc, 101));
    TEST_ASSERT_TRUE(c.addDevice(4, DeviceRole::Pc, 201));
    TEST_ASSERT_TRUE(c.bindDestination(1, 0));
    TEST_ASSERT_TRUE(c.bindDestination(3, 1));
    for (uint32_t serial = 1; serial <= 4; ++serial) {
        TEST_ASSERT_TRUE(c.arm(serial));
        s.noteLink(serial, true, 0);
    }
    DeliveryRequest r = request(0, 1, 2, 5000, 10000000, 3000000);
    TEST_ASSERT_FALSE(w.enqueue(r, 0)); /* discovery/arming is not zone authority */
    constexpr irr_zone_id_t zone = UINT64_C(9007199254740993);
    TEST_ASSERT_TRUE(c.bindZone(zone, 0, 2, 1, 2));
    TEST_ASSERT_FALSE(c.addDevice(0, DeviceRole::Vc, 100));
    TEST_ASSERT_FALSE(c.addDevice(5, DeviceRole::Vc, 0));
    TEST_ASSERT_FALSE(c.replaceDevice(1, 0, 100)); /* cannot turn a VC into VC-less */
    TEST_ASSERT_TRUE(c.bindZone(zone, 0, 2, 1, 2)); /* idempotent publication */
    TEST_ASSERT_FALSE(c.bindZone(zone, 1, 2, 3, 2));
    TEST_ASSERT_FALSE(c.bindZone(88u, 0, 2, 1, 2));
    TEST_ASSERT_FALSE(w.enqueue(r, 0)); /* wrong outlet */
    r.valve_index = 2;
    r.pc_serial = 4;
    TEST_ASSERT_FALSE(w.enqueue(r, 0));
    r.pc_serial = 2;
    r.vc_serial = 3;
    TEST_ASSERT_FALSE(w.enqueue(r, 0));
    r.vc_serial = 1;
    r.zone_id = 99u;
    TEST_ASSERT_FALSE(w.enqueue(r, 0));
    TEST_ASSERT_EQUAL_UINT32(0u, store.journal.count);
    r.zone_id = IRR_ZONE_ID_NONE; /* owner resolves the commissioned stable ID */
    TEST_ASSERT_TRUE(w.enqueue(r, 0));
    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&store, 1u, &entry));
    TEST_ASSERT_EQUAL_UINT64(zone, entry.request.zone_id);
    TEST_ASSERT_EQUAL_UINT8(2u, entry.binding.physical_outlet);
    Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)w.step(0, fb).kind);
    TEST_ASSERT_EQUAL_UINT64(zone, w.current().zone_id);
}

static void test_queued_binding_is_not_retargeted_by_serial_replacement(void)
{
    reset_operation_media();
    irr_operation_store_t store;
    recover_operation_store(store);
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    w.attachOperationStore(&store);
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);
    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000), 0));
    TEST_ASSERT_TRUE(c.replaceDevice(1, 3, 101));
    TEST_ASSERT_TRUE(c.arm(3));
    s.noteLink(3, true, 0);
    const ZoneBinding *zone = c.zoneForDestination(0);
    TEST_ASSERT_NOT_NULL(zone);
    TEST_ASSERT_EQUAL_UINT64(42u, zone->zone_id);
    TEST_ASSERT_EQUAL_UINT32(3u, zone->target.vc_serial);
    Feedback fb;
    for (irr_time_us now = 0; now < 3; ++now)
        TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(now, fb).kind);
    irr_operation_store_entry_t entry;
    TEST_ASSERT_TRUE(irr_operation_store_get(&store, 1u, &entry));
    TEST_ASSERT_FALSE(entry.dispatch_intent);
    TEST_ASSERT_EQUAL_UINT32(1u, entry.binding.vc_serial); /* immutable old target */
}

static void test_window_must_fit_deadline_and_stop_isolation_envelope(void)
{
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    DeliveryRequest r = request(0, 1, 2, 5000, 10000000, 3000000);
    r.window_start_us = 0;
    r.window_close_us = 12000000; /* deadline + PC stop, but no VC close */
    irr_operation_id_t id = 99;
    TEST_ASSERT_FALSE(w.enqueue(r, 0, &id));
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_ID_NONE, id);
    TEST_ASSERT_FALSE(w.hasQueuedWork());
    r.window_close_us = 13000000;
    TEST_ASSERT_TRUE(w.enqueue(r, 0, &id));
    TEST_ASSERT_EQUAL_UINT64(1, id);
}

static void test_window_close_blocks_queued_or_partly_prepared_dispatch(void)
{
    for (unsigned opened = 0; opened < 2; ++opened) {
        reset_operation_media();
        irr_operation_store_t store;
        recover_operation_store(store);
        CommissioningCoordinator c;
        DeviceSupervisor s(c);
        WateringCoordinator w(c, s);
        w.attachOperationStore(&store);
        commission(c, 1, 2);
        s.noteLink(1, true, 0);
        s.noteLink(2, true, 0);
        DeliveryRequest r = request(0, 1, 2, 5000, 10000000, 3000000);
        r.window_start_us = 0;
        r.window_close_us = 13000000;
        TEST_ASSERT_TRUE(w.enqueue(r, 0));
        Feedback fb;
        if (opened != 0u) {
            TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)w.step(0, fb).kind);
            fb.vc_open_ack = true;
            (void)w.step(1000, fb);
        }
        WcCommand cmd = w.step(13000000, fb);
        TEST_ASSERT_EQUAL_INT((int)(opened ? WcCmdKind::VcClose : WcCmdKind::None),
                              (int)cmd.kind);
        TEST_ASSERT_NOT_EQUAL((int)WcCmdKind::PcStart, (int)cmd.kind);
        irr_operation_store_entry_t entry;
        TEST_ASSERT_TRUE(irr_operation_store_get(&store, 1u, &entry));
        TEST_ASSERT_EQUAL_INT(opened != 0u, entry.dispatch_intent);
        TEST_ASSERT_EQUAL_INT64(13000000, entry.request.window_close_us);
    }
}

static void test_window_accounts_for_queued_and_active_predecessors(void)
{
    for (unsigned active = 0; active < 2; ++active) {
        CommissioningCoordinator c;
        DeviceSupervisor s(c);
        WateringCoordinator w(c, s);
        commission(c, 1, 2);
        s.noteLink(1, true, 0);
        s.noteLink(2, true, 0);
        DeliveryRequest first = request(0, 1, 2, 5000, 10000000, 3000000);
        TEST_ASSERT_TRUE(w.enqueue(first, 0));
        Feedback fb;
        if (active) {
            TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)w.step(0, fb).kind);
        }
        DeliveryRequest second = first;
        second.window_start_us = 0;
        second.window_close_us = 20000000;
        second.deadline = 15000000; /* predecessor may finish at 13s: < one 3s permit */
        irr_operation_id_t id = 99;
        TEST_ASSERT_FALSE(w.enqueue(second, 0, &id));
        TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_ID_NONE, id);
        second.deadline = 16000000;
        TEST_ASSERT_TRUE(w.enqueue(second, 0, &id));
        TEST_ASSERT_EQUAL_UINT64(2, id);
        DeliveryRequest third = second;
        third.window_close_us = 24000000;
        third.pc_permit_us = 1000000;
        third.deadline = 19000000; /* include the second queue entry's isolation */
        TEST_ASSERT_FALSE(w.enqueue(third, 0));
        third.deadline = 20000000;
        TEST_ASSERT_TRUE(w.enqueue(third, 0));
    }
}

static void test_window_checks_do_not_invent_vc_time_or_overflow(void)
{
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    DeliveryRequest r = request(0, 0, 2, 5000, 10000000, 3000000);
    r.window_start_us = 0;
    r.window_close_us = 12000000; /* VC-less line reserves PC stop only */
    TEST_ASSERT_TRUE(w.enqueue(r, 0));

    WateringCoordinator other(c, s);
    r.deadline = INT64_MAX - 2;
    r.window_close_us = INT64_MAX - 1;
    TEST_ASSERT_FALSE(other.enqueue(r, INT64_MAX - 10000000));
    r.deadline = 2000000;
    r.window_close_us = 5000000;
    TEST_ASSERT_FALSE(other.enqueue(r, 0)); /* even the first permit cannot fit */
    TEST_ASSERT_FALSE(other.hasQueuedWork());
}

static void test_infeasible_window_has_no_durable_admission_side_effects(void)
{
    reset_operation_media();
    irr_operation_store_t store;
    recover_operation_store(store);
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    TEST_ASSERT_TRUE(w.attachOperationStore(&store));
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);
    DeliveryRequest r = request(0, 1, 2, 5000, 10000000, 3000000);
    r.window_start_us = 0;
    r.window_close_us = 12000000;
    uint32_t head = store.journal.head;
    TEST_ASSERT_FALSE(w.enqueue(r, 0));
    TEST_ASSERT_EQUAL_UINT32(head, store.journal.head);
    TEST_ASSERT_FALSE(w.hasQueuedWork());
    r.window_close_us = 13000000;
    irr_operation_id_t id = IRR_OPERATION_ID_NONE;
    TEST_ASSERT_TRUE(w.enqueue(r, 0, &id));
    TEST_ASSERT_EQUAL_UINT64(1, id);
}

static void test_invalid_volume_permit_and_outlet_do_not_consume_identity(void)
{
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    DeliveryRequest r = request(0, 1, 2, 5000, 10000000, 3000000);
    irr_operation_id_t id = 99u;
    r.volume_ul = IRR_OPERATION_VOLUME_UNKNOWN;
    TEST_ASSERT_FALSE(w.enqueue(r, 0, &id));
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_ID_NONE, id);
    r.volume_ul = 5000;
    r.pc_permit_us = INT64_MAX;
    TEST_ASSERT_FALSE(w.enqueue(r, 0, &id));
    r.pc_permit_us = 3000000;
    r.valve_index = 4;
    TEST_ASSERT_FALSE(w.enqueue(r, 0, &id));
    r.valve_index = 0;
    TEST_ASSERT_TRUE(w.enqueue(r, 0, &id));
    TEST_ASSERT_EQUAL_UINT64(1u, id);
}

static void test_replaced_devices_cannot_rejoin_commissioned_authority(void)
{
    for (uint32_t old_serial = 1; old_serial <= 2; ++old_serial) {
        CommissioningCoordinator c;
        DeviceSupervisor s(c);
        commission(c, 1, 2);
        TEST_ASSERT_TRUE(c.replaceDevice(old_serial, 5, 201));
        const DeviceRecord *old = c.find(old_serial);
        TEST_ASSERT_NOT_NULL(old);
        TEST_ASSERT_TRUE(old->retired);
        TEST_ASSERT_FALSE(c.arm(old_serial));
        TEST_ASSERT_FALSE(c.setRevision(old_serial, 88));
        TEST_ASSERT_FALSE(c.bindDestination(old_serial, 1));
        TEST_ASSERT_FALSE(c.replaceDevice(old_serial, 6, 202));
        s.noteLink(old_serial, true, 0);
        s.reconcileReconnect(old_serial, 0);
        s.markAckPending(old_serial, true, 0);
        s.setLease(old_serial, 10000000);
        TEST_ASSERT_FALSE(s.reachable(old_serial));
        TEST_ASSERT_FALSE(s.hasPendingAck(old_serial));
        TEST_ASSERT_FALSE(s.leaseHolds(old_serial, 0));
        if (old_serial == 2)
            TEST_ASSERT_FALSE(c.bindZone(99u, 1, old_serial, 0, 1));
        else
            TEST_ASSERT_FALSE(c.bindZone(99u, 1, 2, old_serial, 0));
    }
}

static void test_lease_open_and_renew_reject_absolute_expiry_overflow(void)
{
    for (unsigned renew = 0; renew < 2; ++renew) {
        CommissioningCoordinator c;
        DeviceSupervisor s(c);
        WateringCoordinator w(c, s);
        commission(c, 1, 2);
        constexpr irr_time_us early = INT64_MAX - 6000000;
        constexpr irr_time_us late = INT64_MAX - 1000000;
        s.noteLink(1, true, early);
        s.noteLink(2, true, early);
        DeliveryRequest r = request(0, 1, 2, 5000, INT64_MAX - 1, 3000000);
        TEST_ASSERT_TRUE(w.enqueue(r, early));
        Feedback fb;
        if (renew != 0u) {
            TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)w.step(early, fb).kind);
            fb.vc_open_ack = true;
        }
        WcCommand cmd = w.step(late, fb);
        TEST_ASSERT_EQUAL_INT((int)(renew ? WcCmdKind::VcClose : WcCmdKind::None), (int)cmd.kind);
        TEST_ASSERT_FALSE(s.permitAllowed(1, INT64_MAX, INT64_MAX, late));
        TEST_ASSERT_FALSE(s.permitAllowed(1, 1, 0, -1));
    }
}

static void test_uncertain_terminal_cancels_queue_despite_ram_acknowledgement(void)
{
    reset_operation_media();
    irr_operation_store_t store;
    recover_operation_store(store);
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    w.attachOperationStore(&store);
    commission_three(c);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);
    s.noteLink(3, true, 0);
    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000), 0));
    TEST_ASSERT_TRUE(w.enqueue(request(1, 3, 2, 5000, 10000000, 3000000), 0));
    Feedback fb;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)w.step(0, fb).kind);
    fb.vc_open_ack = true;
    (void)w.step(1000, fb);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart, (int)w.step(2000, fb).kind);
    fb.pc_dose_complete = true;
    fb.pc_dose_validity = IRR_VALIDITY_INVALID;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop, (int)w.step(3000, fb).kind);
    fb.pc_terminal = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose, (int)w.step(4000, fb).kind);
    fb.vc_closed_ack = true;
    (void)w.step(5000, fb);
    TEST_ASSERT_TRUE(store.ready);
    TEST_ASSERT_TRUE(irr_operation_store_recovery_required(&store));
    w.clearInhibition(0);
    w.clearInhibition(1);
    for (irr_time_us now = 6000; now <= 10000; now += 1000)
        TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)w.step(now, fb).kind);
    irr_operation_store_entry_t queued;
    TEST_ASSERT_TRUE(irr_operation_store_get(&store, 2u, &queued));
    TEST_ASSERT_TRUE(queued.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_CANCELLED, queued.view.outcome);
    TEST_ASSERT_FALSE(queued.dispatch_intent);
    TEST_ASSERT_TRUE(w.isInhibited(35));
    w.clearInhibition(0);
    TEST_ASSERT_FALSE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000), 10000));
}

static void test_recovery_gate_preserves_active_stop_then_isolation(void)
{
    reset_operation_media();
    irr_operation_store_t store;
    recover_operation_store(store);
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    w.attachOperationStore(&store);
    commission(c, 1, 2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);
    TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000), 0));
    Feedback fb;
    (void)w.step(0, fb);
    fb.vc_open_ack = true;
    (void)w.step(1000, fb);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart, (int)w.step(2000, fb).kind);
    /* Inject an independent persisted unknown draw, not a RAM-only flag. */
    irr_operation_admission_t external{};
    external.request.trigger = IRR_OP_TRIGGER_MAINTENANCE;
    external.request.zone_id = 99u;
    external.request.requested_volume_ul = 100u;
    external.request.window_start_us = IRR_TIME_NEVER;
    external.request.window_close_us = IRR_TIME_NEVER;
    external.request.expiry_us = 10000000;
    external.binding = {4u, 3u, 0u};
    irr_operation_id_t id = IRR_OPERATION_ID_NONE;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&store, &external, 2000, &id, nullptr));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_dispatch_intent(&store, id, IRR_OP_PHASE_OPENING, 2000, nullptr));
    irr_operation_result_t uncertain{};
    uncertain.id = id;
    uncertain.outcome = IRR_OP_OUTCOME_UNCERTAIN;
    uncertain.common_meter_ul = IRR_OPERATION_VOLUME_UNKNOWN;
    uncertain.estimated_destination_ul = IRR_OPERATION_VOLUME_UNKNOWN;
    uncertain.uncertain_ul = IRR_OPERATION_VOLUME_UNKNOWN;
    uncertain.finished_us = 3000;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_finish(&store, &uncertain, nullptr));
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop, (int)w.step(4000, fb).kind);
    fb.pc_terminal = true;
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose, (int)w.step(5000, fb).kind);
    fb.vc_closed_ack = true;
    (void)w.step(6000, fb);
    irr_operation_store_entry_t active;
    TEST_ASSERT_TRUE(irr_operation_store_get(&store, 1u, &active));
    TEST_ASSERT_TRUE(active.terminal_committed);
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_UNCERTAIN, active.view.outcome);
    TEST_ASSERT_EQUAL_UINT32(0u, store.active_count);
    TEST_ASSERT_TRUE(irr_operation_store_recovery_required(&store));
}

static void test_known_vcless_success_does_not_latch_recovery(void)
{
    reset_operation_media();
    irr_operation_store_t store;
    recover_operation_store(store);
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    w.attachOperationStore(&store);
    TEST_ASSERT_TRUE(c.addDevice(2, DeviceRole::Pc, 2));
    TEST_ASSERT_TRUE(c.bindZone(73u, 4, 2, 0, 1));
    TEST_ASSERT_TRUE(c.arm(2));
    s.noteLink(2, true, 0);
    for (irr_time_us i = 0; i < 2; ++i) {
        irr_time_us now = i * 10000;
        DeliveryRequest r = request(4, 0, 2, 5000, 10000000, 3000000);
        r.valve_index = 1;
        TEST_ASSERT_TRUE(w.enqueue(r, now));
        Feedback fb;
        (void)w.step(now, fb);
        TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart, (int)w.step(now + 1, fb).kind);
        fb.pc_dose_complete = true;
        fb.pc_dose_ul = 5000;
        fb.pc_dose_validity = IRR_VALIDITY_VALID;
        TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop, (int)w.step(now + 2, fb).kind);
        fb.pc_terminal = true;
        (void)w.step(now + 3, fb);
        irr_operation_store_entry_t entry;
        TEST_ASSERT_TRUE(irr_operation_store_get(&store, (uint64_t)i + 1u, &entry));
        TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_SUCCESS, entry.view.outcome);
        TEST_ASSERT_EQUAL_UINT8(IRR_ISOLATION_ELECTRICAL, entry.view.isolation_quality);
        TEST_ASSERT_EQUAL_UINT64(5000u, entry.view.common_meter_ul);
        TEST_ASSERT_FALSE(irr_operation_store_recovery_required(&store));
        (void)w.step(now + 4, fb);
    }
    irr_operation_store_t recovered;
    recover_operation_store(recovered);
    TEST_ASSERT_TRUE(recovered.ready);
    TEST_ASSERT_FALSE(irr_operation_store_recovery_required(&recovered));
}

static void test_terminal_evidence_is_not_rewritten_by_a_late_stop(void)
{
    for (unsigned variant = 0; variant < 4u; ++variant) {
        reset_operation_media();
        irr_operation_store_t store;
        recover_operation_store(store);
        CommissioningCoordinator c;
        DeviceSupervisor s(c);
        WateringCoordinator w(c, s);
        w.attachOperationStore(&store);
        const bool vcless = variant == 2u;
        if (vcless) {
            TEST_ASSERT_TRUE(c.addDevice(2, DeviceRole::Pc, 2));
            TEST_ASSERT_TRUE(c.bindZone(73u, 0, 2, 0, 0));
            TEST_ASSERT_TRUE(c.arm(2));
        } else {
            commission(c, 1, 2);
            s.noteLink(1, true, 0);
        }
        s.noteLink(2, true, 0);
        TEST_ASSERT_TRUE(w.enqueue(request(0, vcless ? 0 : 1, 2, 5000,
                                            10000000, 3000000), 0));
        Feedback fb;
        (void)w.step(0, fb);
        fb.vc_open_ack = true;
        (void)w.step(1, fb);
        if (!vcless) (void)w.step(2, fb);
        fb.pc_dose_ul = 1000;
        fb.pc_dose_validity = IRR_VALIDITY_VALID;
        fb.pc_terminal = variant == 0u; /* ambiguous, unsolicited terminal */
        (void)w.step(3, fb);
        if (variant == 0u) {
            TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Isolating, (int)w.phase());
            TEST_ASSERT_TRUE(w.stopOperation(1u, 4));
            TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Isolating, (int)w.phase());
            fb.vc_closed_ack = true;
            (void)w.step(5, fb);
        } else {
            if (variant == 3u) {
                fb.pc_dose_complete = true;
                fb.pc_dose_ul = 5000;
            } else {
                TEST_ASSERT_TRUE(w.stopOperation(1u, 4));
            }
            TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop, (int)w.step(4, fb).kind);
            fb.pc_terminal = true;
            if (variant == 1u) fb.pc_dose_validity = IRR_VALIDITY_INVALID;
            (void)w.step(5, fb);
            if (!vcless) {
                fb.vc_closed_ack = true;
                /* A previously verified final total must survive later missing fields. */
                if (variant == 3u) fb.pc_dose_validity = IRR_VALIDITY_UNKNOWN;
                (void)w.step(6, fb);
            }
        }
        irr_operation_store_entry_t entry;
        TEST_ASSERT_TRUE(irr_operation_store_get(&store, 1u, &entry));
        TEST_ASSERT_TRUE(entry.terminal_committed);
        TEST_ASSERT_EQUAL_INT(vcless ? IRR_OP_OUTCOME_CANCELLED : variant == 3u ?
            IRR_OP_OUTCOME_SUCCESS : IRR_OP_OUTCOME_UNCERTAIN, entry.view.outcome);
        TEST_ASSERT_EQUAL_UINT64(variant == 3u ? 5000u : 1000u, entry.view.common_meter_ul);
        TEST_ASSERT_EQUAL_UINT64(variant == 1u ? IRR_OPERATION_VOLUME_UNKNOWN : 0u,
                                 entry.view.uncertain_ul);
        TEST_ASSERT_EQUAL_INT(variant < 2u, irr_operation_store_recovery_required(&store));
        if (vcless)
            TEST_ASSERT_EQUAL_UINT8(IRR_ISOLATION_ELECTRICAL, entry.view.isolation_quality);
    }
}

static void test_first_store_attachment_is_rejected_while_volatile_work_is_busy(void)
{
    for (unsigned active = 0; active < 2u; ++active) {
        reset_operation_media();
        irr_operation_store_t store;
        recover_operation_store(store);
        CommissioningCoordinator c;
        DeviceSupervisor s(c);
        WateringCoordinator w(c, s);
        commission(c, 1, 2);
        s.noteLink(1, true, 0);
        s.noteLink(2, true, 0);
        TEST_ASSERT_TRUE(w.enqueue(request(0, 1, 2, 5000, 10000000, 3000000), 0));
        if (active) {
            Feedback fb;
            TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcOpen, (int)w.step(0, fb).kind);
        }
        TEST_ASSERT_FALSE(w.attachOperationStore(&store));
        TEST_ASSERT_FALSE(w.operationStoreReady());
        TEST_ASSERT_EQUAL_UINT32(0u, store.journal.count);
    }
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_full_delivery_uses_real_cores);
    RUN_TEST(test_lost_vc_ack_waits);
    RUN_TEST(test_serialized_deliveries_separate_accounting);
    RUN_TEST(test_lease_margin_renew);
    RUN_TEST(test_pc_only_loss_aborts);
    RUN_TEST(test_vc_only_loss_stops_pc);
    RUN_TEST(test_uncertain_closure_inhibits);
    RUN_TEST(test_aborted_dose_never_resumes);
    RUN_TEST(test_abort_all_cancels_queued_work);
    RUN_TEST(test_accounts_measured_not_requested);
    RUN_TEST(test_invalid_or_unknown_pc_dose_is_not_accounted);
    RUN_TEST(test_pc_fault_with_dose_complete_is_not_success);
    RUN_TEST(test_shared_pc_inhibition_scoped);
    RUN_TEST(test_replacement_preserves_history_requires_arm);
    RUN_TEST(test_conflict_rejected);
    RUN_TEST(test_supervisor_reconnect_clears_link_only);
    RUN_TEST(test_unrecovered_store_rejects_admission);
    RUN_TEST(test_durable_admission_and_intent_before_vc_open);
    RUN_TEST(test_intent_failure_blocks_irreversible_command);
    RUN_TEST(test_success_terminal_is_durable);
    RUN_TEST(test_intermediate_meter_is_retained_without_claiming_finality);
    RUN_TEST(test_abort_all_cancels_admitted_queue_durably);
    RUN_TEST(test_operation_scoped_stop_ignores_stale_id);
    RUN_TEST(test_stop_active_preserves_unrelated_queue);
    RUN_TEST(test_stop_queued_preserves_active_and_other_queue);
    RUN_TEST(test_stop_queued_terminal_failure_fences_admission);
    RUN_TEST(test_stop_queued_with_unready_store_fails_closed);
    RUN_TEST(test_stop_active_with_unready_store_still_issues_safe_stop);
    RUN_TEST(test_queued_request_revalidates_inhibition_before_vc_open);
    RUN_TEST(test_inhibition_after_vc_open_blocks_pc_start);
    RUN_TEST(test_ambiguous_pc_terminal_is_not_success);
    RUN_TEST(test_terminal_commit_full_fences_admission_and_queue);
    RUN_TEST(test_cancel_terminal_failure_fences_queue);
    RUN_TEST(test_abort_with_lost_pc_link_closes_vc_and_records_uncertain);
    RUN_TEST(test_abort_pc_terminal_timeout_still_closes_vc);
    RUN_TEST(test_stop_requested_terminal_timeout_is_uncertain_not_success);
    RUN_TEST(test_isolation_close_timeout_inhibits_uncertain);
    RUN_TEST(test_abort_close_timeout_inhibits_uncertain);
    RUN_TEST(test_pc_loss_abort_waits_for_vc_close_before_terminal);
    RUN_TEST(test_vc_loss_abort_waits_for_bounded_pc_stop);
    RUN_TEST(test_pc_loss_abort_vc_close_timeout_inhibits_uncertain);
    RUN_TEST(test_abort_stale_closed_ack_still_issues_vc_close);
    RUN_TEST(test_await_vc_ack_deadline_aborts_and_closes);
    RUN_TEST(test_abort_preserves_measured_dose);
    RUN_TEST(test_unconfirmed_pc_stop_inhibits_shared_pc_scope);
    RUN_TEST(test_unreachable_vc_ack_is_not_isolation);
    RUN_TEST(test_durable_admission_requires_commissioned_zone_binding);
    RUN_TEST(test_queued_binding_is_not_retargeted_by_serial_replacement);
    RUN_TEST(test_window_close_blocks_queued_or_partly_prepared_dispatch);
    RUN_TEST(test_window_must_fit_deadline_and_stop_isolation_envelope);
    RUN_TEST(test_window_accounts_for_queued_and_active_predecessors);
    RUN_TEST(test_window_checks_do_not_invent_vc_time_or_overflow);
    RUN_TEST(test_infeasible_window_has_no_durable_admission_side_effects);
    RUN_TEST(test_invalid_volume_permit_and_outlet_do_not_consume_identity);
    RUN_TEST(test_replaced_devices_cannot_rejoin_commissioned_authority);
    RUN_TEST(test_lease_open_and_renew_reject_absolute_expiry_overflow);
    RUN_TEST(test_uncertain_terminal_cancels_queue_despite_ram_acknowledgement);
    RUN_TEST(test_recovery_gate_preserves_active_stop_then_isolation);
    RUN_TEST(test_known_vcless_success_does_not_latch_recovery);
    RUN_TEST(test_terminal_evidence_is_not_rewritten_by_a_late_stop);
    RUN_TEST(test_first_store_attachment_is_rejected_while_volatile_work_is_busy);
    return UNITY_END();
}
