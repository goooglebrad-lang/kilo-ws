#include "unity.h"

#include <cstring>

#include "controllers/wc/ccu/watering_loop.h"

extern "C" {
#include "controllers/pc/pc_controller.h"
#include "controllers/vc/vc_controller.h"
#include "shared/control/time.h"
}

using namespace irr::wc;
using Feedback = WateringCoordinator::Feedback;

extern "C" void setUp(void) {}
extern "C" void tearDown(void) {}

/* Applies loop commands to real irr_vc_t / irr_pc_t cores and reports their
 * state back as coordinator feedback. Mirrors the S12 coordinator harness. */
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

static void commission(CommissioningCoordinator &c, DeviceSupervisor &s)
{
    c.addDevice(1, DeviceRole::Vc, 100);
    c.addDevice(2, DeviceRole::Pc, 200);
    c.bindDestination(1, 0);
    c.arm(1);
    c.arm(2);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);
}

static int64_t epoch_at(int hour, int minute)
{
    irr_calendar_t c;
    c.year = 2026;
    c.month = 1;
    c.day = 1;
    c.hour = (uint8_t)hour;
    c.minute = (uint8_t)minute;
    c.second = 0;
    c.millis = 0;
    c.valid = true;
    c.utc_offset_min = 0;
    return irr_calendar_to_epoch(&c);
}

static void drive_loop(WateringLoop &loop, WateringCoordinator &w, Harness &h,
                       int64_t epoch, const irr_telemetry_t *moisture,
                       int max_steps)
{
    Feedback fb;
    irr_time_us now = 0;
    for (int i = 0; i < max_steps && w.phase() != DeliveryPhase::Done; i++) {
        now = (irr_time_us)i * 1000;
        WcCommand cmd = loop.step(now, epoch, fb, moisture, 0);
        h.apply(cmd, now);
        fb = h.feedback(now);
    }
}

static void test_schedule_drives_delivery(void)
{
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    WateringLoop loop(c, s, w);
    commission(c, s);

    Harness h;
    h.init();
    h.pc_target_ul = 5000;
    h.pc_deadline = 10000000;
    h.pc_permit = 3000000;

    WateringEntry e;
    e.destination = 0;
    e.vc_serial = 1;
    e.pc_serial = 2;
    e.volume_ul = 5000;
    e.deadline_us = 10000000;
    e.permit_us = 3000000;
    e.schedule.kind = IRR_RECUR_DAILY;
    e.schedule.hour = 6;
    e.schedule.minute = 0;
    e.schedule.window_minutes = 30;
    e.schedule_enabled = true;
    TEST_ASSERT_TRUE(loop.addEntry(e));

    drive_loop(loop, w, h, epoch_at(6, 0), nullptr, 100);

    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Done, (int)w.phase());
    TEST_ASSERT_EQUAL_UINT64(5000, w.volumeAccounted(0));
    TEST_ASSERT_EQUAL_UINT32(1, loop.schedulesClaimed());
    TEST_ASSERT_TRUE(h.feedback(100 * 1000).pc_dose_complete);
}

static void test_schedule_claims_once(void)
{
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    WateringLoop loop(c, s, w);
    commission(c, s);

    Harness h;
    h.init();
    h.pc_target_ul = 5000;
    h.pc_deadline = 10000000;
    h.pc_permit = 3000000;

    WateringEntry e;
    e.destination = 0;
    e.vc_serial = 1;
    e.pc_serial = 2;
    e.volume_ul = 5000;
    e.deadline_us = 10000000;
    e.permit_us = 3000000;
    e.schedule.kind = IRR_RECUR_DAILY;
    e.schedule.hour = 6;
    e.schedule.minute = 0;
    e.schedule.window_minutes = 30;
    e.schedule_enabled = true;
    TEST_ASSERT_TRUE(loop.addEntry(e));

    /* First run completes one delivery. */
    drive_loop(loop, w, h, epoch_at(6, 0), nullptr, 100);
    TEST_ASSERT_EQUAL_UINT64(5000, w.volumeAccounted(0));
    TEST_ASSERT_EQUAL_UINT32(1, loop.schedulesClaimed());

    /* The same loop must not re-claim the occurrence later in the window. */
    Feedback fb;
    for (int i = 0; i < 5; i++) {
        loop.step((irr_time_us)(100 + i) * 1000, epoch_at(6, 5), fb, nullptr, 0);
    }
    TEST_ASSERT_EQUAL_UINT32(1, loop.schedulesClaimed());
    TEST_ASSERT_EQUAL_UINT64(5000, w.volumeAccounted(0));
}

static void test_moisture_drives_delivery(void)
{
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    WateringLoop loop(c, s, w);
    commission(c, s);

    Harness h;
    h.init();
    h.pc_target_ul = 5000;
    h.pc_deadline = 10000000;
    h.pc_permit = 3000000;

    WateringEntry e;
    e.destination = 0;
    e.vc_serial = 1;
    e.pc_serial = 2;
    e.volume_ul = 5000;
    e.deadline_us = 10000000;
    e.permit_us = 3000000;
    e.moisture.dose_ul = 5000;
    e.moisture.daily_cap_ul = 15000;
    e.moisture.dry_threshold_permille = 300;
    e.moisture.wet_threshold_permille = 600;
    e.moisture.soak_minutes = 30;
    e.moisture_enabled = true;
    TEST_ASSERT_TRUE(loop.addEntry(e));

    irr_telemetry_t m;
    memset(&m, 0, sizeof(m));
    m.value = 100; /* dry */
    m.scale = 0;
    m.quality = IRR_QUALITY_VALID;

    drive_loop(loop, w, h, epoch_at(6, 0), &m, 100);

    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Done, (int)w.phase());
    TEST_ASSERT_EQUAL_UINT64(5000, w.volumeAccounted(0));
    TEST_ASSERT_EQUAL_UINT32(1, loop.dosesReleased());
}

static void test_manual_delivery(void)
{
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    WateringLoop loop(c, s, w);
    commission(c, s);

    Harness h;
    h.init();
    h.pc_target_ul = 5000;
    h.pc_deadline = 10000000;
    h.pc_permit = 3000000;

    TEST_ASSERT_TRUE(loop.manualDeliver(0, 1, 2, 0, 5000, 10000000, 3000000));
    drive_loop(loop, w, h, epoch_at(6, 0), nullptr, 100);

    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Done, (int)w.phase());
    TEST_ASSERT_EQUAL_UINT64(5000, w.volumeAccounted(0));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_schedule_drives_delivery);
    RUN_TEST(test_schedule_claims_once);
    RUN_TEST(test_moisture_drives_delivery);
    RUN_TEST(test_manual_delivery);
    return UNITY_END();
}
