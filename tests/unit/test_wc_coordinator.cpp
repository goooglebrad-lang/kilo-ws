#include "unity.h"

#include <cstring>

#include "controllers/wc/ccu/wc_coordinator.h"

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
            irr_pc_start(&pc, &o, now);
            break;
        }
        case WcCmdKind::PcStop:
            irr_pc_stop(&pc, now);
            break;
        case WcCmdKind::PcRenew:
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
        fb.pc_dose_complete = po.dose_complete;
        fb.pc_dose_ul = po.dose_ul;
        return fb;
    }
};

static void commission(CommissioningCoordinator &c, uint32_t vc_serial,
                       uint32_t pc_serial)
{
    c.addDevice(vc_serial, DeviceRole::Vc, 100);
    c.addDevice(pc_serial, DeviceRole::Pc, 200);
    c.bindDestination(vc_serial, 0);
    c.arm(vc_serial);
    c.arm(pc_serial);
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
    w.step(0, fb);
    fb.vc_open_ack = true;
    w.step(1, fb);
    w.step(2, fb); /* PcStart -> Delivering */

    w.abort(3); /* serious-fault abort mid-delivery */
    w.step(3, fb);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Idle, (int)w.phase());

    /* Reconnection clears the link only; the aborted dose never resumes. */
    w.reconcileReconnect(1, 4);
    w.reconcileReconnect(2, 4);
    TEST_ASSERT_TRUE(s.reachable(1));
    TEST_ASSERT_EQUAL_UINT64(0, w.volumeAccounted(0));
    TEST_ASSERT_FALSE(w.active());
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
    RUN_TEST(test_replacement_preserves_history_requires_arm);
    RUN_TEST(test_conflict_rejected);
    RUN_TEST(test_supervisor_reconnect_clears_link_only);
    return UNITY_END();
}
