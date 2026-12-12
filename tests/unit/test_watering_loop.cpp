// Requirements: WC-T-008
#include "unity.h"
#include <cstring>

#include "controllers/wc/ccu/watering_loop.h"
#include "controllers/wc/ccu/ccu_runtime.h"
#include "shared/comm/sha256.h"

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

static void commission(CommissioningCoordinator &c, DeviceSupervisor &s)
{
    c.addDevice(1, DeviceRole::Vc, 100);
    c.addDevice(2, DeviceRole::Pc, 200);
    c.bindDestination(1, 0);
    TEST_ASSERT_TRUE(c.bindZone(42u, 0, 2, 1, 0));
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
                       int64_t epoch, MoistureSampleFn moisture_fn,
                       void *moisture_ctx, int max_steps)
{
    Feedback fb;
    irr_time_us now = 0;
    for (int i = 0; i < max_steps && w.phase() != DeliveryPhase::Done; i++) {
        now = (irr_time_us)i * 1000;
        WcCommand cmd = loop.step(now, epoch, fb, moisture_fn, moisture_ctx);
        h.apply(cmd, now);
        fb = h.feedback(now);
    }
}

static void test_moisture_fn(void *ctx, uint32_t vc_serial, irr_time_us now_us,
                             irr_telemetry_t *out)
{
    (void)vc_serial;
    (void)now_us;
    const irr_telemetry_t *m = static_cast<const irr_telemetry_t *>(ctx);
    *out = *m;
}

/* Per-VC moisture source for the F07 isolation test: `ctx` is an array of
 * permille readings indexed by vc_serial (0..3). */
static void test_per_vc_moisture_fn(void *ctx, uint32_t vc_serial,
                                    irr_time_us now_us, irr_telemetry_t *out)
{
    const int64_t *permille = static_cast<const int64_t *>(ctx);
    memset(out, 0, sizeof(*out));
    out->value = permille[vc_serial];
    out->scale = 0;
    out->timestamp_us = now_us;
    out->quality = IRR_QUALITY_VALID;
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

    drive_loop(loop, w, h, epoch_at(6, 0), nullptr, nullptr, 100);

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
    drive_loop(loop, w, h, epoch_at(6, 0), nullptr, nullptr, 100);
    TEST_ASSERT_EQUAL_UINT64(5000, w.volumeAccounted(0));
    TEST_ASSERT_EQUAL_UINT32(1, loop.schedulesClaimed());

    /* The same loop must not re-claim the occurrence later in the window. */
    Feedback fb;
    for (int i = 0; i < 5; i++) {
        loop.step((irr_time_us)(100 + i) * 1000, epoch_at(6, 5), fb, nullptr,
                  nullptr);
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
    e.moisture.max_sample_age_us = 1000000;
    e.moisture.campaign_cap_ul = 15000;
    e.moisture.max_campaign_doses = 3;
    e.moisture_enabled = true;
    e.moisture_sensor_serial = 1;
    TEST_ASSERT_TRUE(loop.addEntry(e));

    irr_telemetry_t m;
    memset(&m, 0, sizeof(m));
    m.value = 100; /* dry */
    m.scale = 0;
    m.quality = IRR_QUALITY_VALID;

    drive_loop(loop, w, h, epoch_at(6, 0), test_moisture_fn, &m, 100);

    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Done, (int)w.phase());
    TEST_ASSERT_EQUAL_UINT64(5000, w.volumeAccounted(0));
    TEST_ASSERT_EQUAL_UINT32(1, loop.dosesReleased());
}

static void test_per_zone_moisture_isolation(void)
{
    /* F07: a dry VC must not release a dose on a different (wet) VC's zone. */
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    WateringLoop loop(c, s, w);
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

    auto add_moisture = [&](int dest, uint32_t vc) {
        WateringEntry e;
        e.destination = dest;
        e.vc_serial = vc;
        e.pc_serial = 2;
        e.volume_ul = 5000;
        e.deadline_us = 10000000;
        e.permit_us = 3000000;
        e.moisture.dose_ul = 5000;
        e.moisture.daily_cap_ul = 15000;
        e.moisture.dry_threshold_permille = 300;
        e.moisture.wet_threshold_permille = 600;
        e.moisture.soak_minutes = 30;
        e.moisture.max_sample_age_us = 1000000;
        e.moisture.campaign_cap_ul = 15000;
        e.moisture.max_campaign_doses = 3;
        e.moisture_enabled = true;
        e.moisture_sensor_serial = vc;
        return loop.addEntry(e);
    };
    TEST_ASSERT_TRUE(add_moisture(0, 1)); /* dry */
    TEST_ASSERT_TRUE(add_moisture(1, 3)); /* wet */

    const int64_t permille[4] = {0, 100, 0, 900}; /* vc1 dry, vc3 wet */

    Feedback fb;
    loop.step(0, epoch_at(6, 0), fb, test_per_vc_moisture_fn,
              (void *)permille);

    /* Only the dry zone released a dose. */
    TEST_ASSERT_EQUAL_UINT32(1, loop.dosesReleased());
    TEST_ASSERT_EQUAL_INT(0, w.current().destination);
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

    TEST_ASSERT_TRUE(loop.manualDeliver(0, 1, 2, 0, 5000, 10000000, 3000000, 0));
    drive_loop(loop, w, h, epoch_at(6, 0), nullptr, nullptr, 100);

    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Done, (int)w.phase());
    TEST_ASSERT_EQUAL_UINT64(5000, w.volumeAccounted(0));
}

static WateringEntry moisture_entry_with_window()
{
    WateringEntry e{};
    e.destination = 0;
    e.vc_serial = 1;
    e.pc_serial = 2;
    e.volume_ul = 5000;
    e.deadline_us = 10000000;
    e.permit_us = 3000000;
    e.schedule.kind = IRR_RECUR_DAILY;
    e.schedule.hour = 6;
    e.schedule.window_minutes = 30;
    e.schedule_enabled = true;
    e.moisture_enabled = true;
    e.moisture = {5000, 15000, 300, 600, 30, 1000000, 0, 15000, 3, 0};
    e.moisture_sensor_serial = 1;
    return e;
}

static void test_moisture_recurrence_only_gates_eligibility(void)
{
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    WateringLoop loop(c, s, w);
    commission(c, s);
    TEST_ASSERT_TRUE(loop.addEntry(moisture_entry_with_window()));
    irr_telemetry_t sample{};
    sample.value = 900;
    sample.quality = IRR_QUALITY_VALID;
    Feedback fb;
    (void)loop.step(0, epoch_at(6, 0), fb, test_moisture_fn, &sample);
    TEST_ASSERT_EQUAL_UINT32(0, loop.schedulesClaimed());
    TEST_ASSERT_EQUAL_UINT32(0, loop.dosesReleased());
    TEST_ASSERT_FALSE(w.active());
    TEST_ASSERT_TRUE(loop.rearmMoisture(0, 1000)); /* wet target is a campaign latch */
    sample.value = 100;
    sample.timestamp_us = 1000;
    (void)loop.step(1000, epoch_at(6, 1), fb, test_moisture_fn, &sample);
    TEST_ASSERT_EQUAL_UINT32(0, loop.schedulesClaimed());
    TEST_ASSERT_EQUAL_UINT32(1, loop.dosesReleased());
}

static void test_civil_jump_does_not_complete_moisture_soak(void)
{
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    WateringLoop loop(c, s, w);
    commission(c, s);
    WateringEntry e = moisture_entry_with_window();
    e.schedule_enabled = false;
    TEST_ASSERT_TRUE(loop.addEntry(e));
    irr_telemetry_t sample{};
    sample.value = 100;
    sample.quality = IRR_QUALITY_VALID;
    Feedback fb;
    (void)loop.step(0, epoch_at(6, 0), fb, test_moisture_fn, &sample);
    TEST_ASSERT_EQUAL_UINT32(1, loop.dosesReleased());
    (void)loop.step(1000000, epoch_at(6, 0) + 86400, fb,
                    test_moisture_fn, &sample);
    TEST_ASSERT_EQUAL_UINT32(1, loop.dosesReleased());
}

static void test_pending_delivery_cannot_age_out_of_soak(void)
{
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    WateringLoop loop(c, s, w);
    commission(c, s);
    WateringEntry e = moisture_entry_with_window();
    e.schedule_enabled = false;
    TEST_ASSERT_TRUE(loop.addEntry(e));
    irr_telemetry_t sample{};
    sample.value = 100;
    sample.quality = IRR_QUALITY_VALID;
    Feedback fb;
    (void)loop.step(0, epoch_at(6, 0), fb, test_moisture_fn, &sample);
    /* No actuator completion; even a full monotonic soak may not repeat work. */
    s.noteLink(1, true, INT64_C(1801000000));
    s.noteLink(2, true, INT64_C(1801000000));
    (void)loop.step(INT64_C(1801000000), epoch_at(6, 0), fb,
                    test_moisture_fn, &sample);
    TEST_ASSERT_EQUAL_UINT32(1, loop.dosesReleased());
}

static void test_soak_starts_after_observed_completion(void)
{
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    WateringLoop loop(c, s, w);
    commission(c, s);
    WateringEntry e = moisture_entry_with_window();
    e.schedule_enabled = false;
    TEST_ASSERT_TRUE(loop.addEntry(e));
    Harness h;
    h.init();
    h.pc_target_ul = 5000;
    h.pc_deadline = 10000000;
    h.pc_permit = 3000000;
    irr_telemetry_t sample{};
    sample.value = 100;
    sample.quality = IRR_QUALITY_VALID;
    drive_loop(loop, w, h, epoch_at(6, 0), test_moisture_fn, &sample, 100);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Done, (int)w.phase());
    (void)loop.step(1000000, epoch_at(6, 0), h.feedback(1000000),
                    test_moisture_fn, &sample); /* observe terminal, start soak */
    s.noteLink(1, true, INT64_C(1800999999));
    s.noteLink(2, true, INT64_C(1800999999));
    (void)loop.step(INT64_C(1800999999), epoch_at(6, 0),
                    h.feedback(INT64_C(1800999999)), test_moisture_fn, &sample);
    TEST_ASSERT_EQUAL_UINT32(1, loop.dosesReleased());
    sample.timestamp_us = INT64_C(1801000000); /* an actual new sensor acquisition */
    (void)loop.step(INT64_C(1801000000), epoch_at(6, 0),
                    h.feedback(INT64_C(1801000000)), test_moisture_fn, &sample);
    TEST_ASSERT_EQUAL_UINT32(2, loop.dosesReleased());
}

static void test_invalid_moisture_config_never_falls_back_to_schedule(void)
{
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    WateringLoop loop(c, s, w);
    WateringEntry e = moisture_entry_with_window();
    e.moisture.dose_ul = 0u;
    TEST_ASSERT_FALSE(loop.addEntry(e));
    TEST_ASSERT_EQUAL_size_t(0u, loop.entryCount());
}

static void test_unrelated_done_cannot_release_cancelled_pending_dose(void)
{
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    WateringLoop loop(c, s, w);
    commission(c, s);
    WateringEntry e = moisture_entry_with_window();
    e.schedule_enabled = false;
    e.moisture.soak_minutes = 0; /* exposes any incorrect same-tick re-admission */
    TEST_ASSERT_TRUE(loop.addEntry(e));
    DeliveryRequest older;
    older.destination = 0;
    older.vc_serial = 1;
    older.pc_serial = 2;
    older.volume_ul = 5000;
    older.deadline = 10000000;
    older.pc_permit_us = 3000000;
    older.trigger = IRR_OP_TRIGGER_MOISTURE;
    irr_operation_id_t older_id = IRR_OPERATION_ID_NONE;
    TEST_ASSERT_TRUE(w.enqueue(older, 0, &older_id));
    TEST_ASSERT_NOT_EQUAL(IRR_OPERATION_ID_NONE, older_id);
    Harness h;
    h.init();
    h.pc_target_ul = 5000;
    h.pc_deadline = 10000000;
    h.pc_permit = 3000000;
    irr_telemetry_t sample{};
    sample.value = 100;
    sample.quality = IRR_QUALITY_VALID;
    drive_loop(loop, w, h, epoch_at(6, 0), test_moisture_fn, &sample, 100);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Done, (int)w.phase());
    TEST_ASSERT_EQUAL_UINT64(older_id, w.current().operation_id);
    TEST_ASSERT_EQUAL_UINT32(1, loop.dosesReleased());
    w.abortAll(100000); /* cancels the loop's queued operation, not older Done */
    (void)loop.step(100000, epoch_at(6, 0), h.feedback(100000), test_moisture_fn, &sample);
    TEST_ASSERT_EQUAL_UINT32(1, loop.dosesReleased());
    (void)loop.step(200000, epoch_at(6, 0), h.feedback(200000), test_moisture_fn, &sample);
    TEST_ASSERT_EQUAL_UINT32(1, loop.dosesReleased());
}

static void test_invalid_completion_time_does_not_release_pending(void)
{
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    WateringLoop loop(c, s, w);
    commission(c, s);
    WateringEntry e = moisture_entry_with_window();
    e.schedule_enabled = false;
    TEST_ASSERT_TRUE(loop.addEntry(e));
    Harness h;
    h.init();
    h.pc_target_ul = 5000;
    h.pc_deadline = 10000000;
    h.pc_permit = 3000000;
    irr_telemetry_t sample{};
    sample.value = 100;
    sample.quality = IRR_QUALITY_VALID;
    drive_loop(loop, w, h, epoch_at(6, 0), test_moisture_fn, &sample, 100);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Done, (int)w.phase());
    loop.trackPending(-1);
    loop.trackPending(IRR_TIME_NEVER);
    loop.trackPending(0); /* before the last valid in-flight hold */
    (void)loop.step(1000000, epoch_at(6, 0), h.feedback(1000000), test_moisture_fn, &sample);
    s.noteLink(1, true, INT64_C(1800999999));
    s.noteLink(2, true, INT64_C(1800999999));
    (void)loop.step(INT64_C(1800999999), epoch_at(6, 0),
                    h.feedback(INT64_C(1800999999)), test_moisture_fn, &sample);
    TEST_ASSERT_EQUAL_UINT32(1, loop.dosesReleased());
}

static uint32_t doses_in_long_weekly_window(int64_t epoch)
{
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    WateringLoop loop(c, s, w);
    commission(c, s);
    WateringEntry e = moisture_entry_with_window();
    e.schedule.kind = IRR_RECUR_WEEKLY;
    e.schedule.weekday_mask = 1u << 3; /* Thursday, 2026-01-01 */
    e.schedule.window_minutes = 3u * 24u * 60u;
    TEST_ASSERT_TRUE(loop.addEntry(e));
    irr_telemetry_t sample{};
    sample.value = 100;
    sample.quality = IRR_QUALITY_VALID;
    Feedback fb;
    (void)loop.step(0, epoch, fb, test_moisture_fn, &sample);
    return loop.dosesReleased();
}

static void test_moisture_uses_whole_multi_day_recurrence_window(void)
{
    int64_t close = epoch_at(6, 0) + 3 * INT64_C(86400);
    TEST_ASSERT_EQUAL_UINT32(1, doses_in_long_weekly_window(close - 14));
    TEST_ASSERT_EQUAL_UINT32(0, doses_in_long_weekly_window(close - 13)); /* cleanup cannot fit */
    TEST_ASSERT_EQUAL_UINT32(0, doses_in_long_weekly_window(close - 2));
    TEST_ASSERT_EQUAL_UINT32(0, doses_in_long_weekly_window(close - 1)); /* phase unknown */
    TEST_ASSERT_EQUAL_UINT32(0, doses_in_long_weekly_window(close));
}

static void test_policy_window_close_is_preserved_in_durable_admission(void)
{
    for (unsigned moisture = 0; moisture < 2; ++moisture) {
        uint8_t backing[2048];
        std::memset(backing, 0xFF, sizeof(backing));
        irr_media_t media;
        irr_media_init(&media, IRR_MEDIA_FRAM, backing, sizeof(backing), 1u);
        irr_operation_store_t store;
        irr_operation_store_init(&store, &media, 0u, sizeof(backing));
        CommissioningCoordinator c;
        DeviceSupervisor s(c);
        WateringCoordinator w(c, s);
        WateringLoop loop(c, s, w);
        TEST_ASSERT_TRUE(irr_operation_store_set_policy_callback(&store, WateringLoop::policyRecord, &loop));
        (void)irr_operation_store_recover(&store);
        w.attachOperationStore(&store);
        commission(c, s);
        TEST_ASSERT_TRUE(loop.manualDeliver(0, 1, 2, 0, 5000, 10000000, 3000000, 0));
        WateringEntry e = moisture_entry_with_window();
        e.schedule.window_minutes = 1;
        e.moisture_enabled = moisture != 0u;
        e.deadline_us = 20000000;
        TEST_ASSERT_TRUE(loop.addEntry(e));
        irr_telemetry_t sample{};
        sample.value = 100;
        sample.quality = IRR_QUALITY_VALID;
        Feedback fb;
        (void)loop.step(0, epoch_at(6, 0), fb, test_moisture_fn, &sample);
        irr_operation_store_entry_t queued;
        TEST_ASSERT_TRUE(irr_operation_store_get(&store, 2u, &queued));
        TEST_ASSERT_EQUAL_UINT64(42u, queued.request.zone_id);
        TEST_ASSERT_EQUAL_INT64(0, queued.request.window_start_us);
        TEST_ASSERT_EQUAL_INT64(59000000, queued.request.window_close_us);
        TEST_ASSERT_FALSE(queued.dispatch_intent);
        TEST_ASSERT_EQUAL_INT64(20000000, queued.request.expiry_us);
        TEST_ASSERT_EQUAL_INT64(epoch_at(6, 0), queued.request.civil_open_epoch_s);
        TEST_ASSERT_EQUAL_INT64(epoch_at(6, 1), queued.request.civil_close_epoch_s);
    }
}

static void test_queued_schedule_revalidates_civil_and_monotonic_windows(void)
{
    for (unsigned correction = 0; correction < 4; ++correction) {
        CommissioningCoordinator c;
        DeviceSupervisor s(c);
        WateringCoordinator w(c, s);
        WateringLoop loop(c, s, w);
        commission(c, s);
        WateringEntry e = moisture_entry_with_window();
        e.moisture_enabled = false;
        e.deadline_us = 10000000;
        TEST_ASSERT_TRUE(loop.addEntry(e));
        Feedback fb;
        (void)loop.step(0, epoch_at(6, 0), fb, nullptr, nullptr);
        TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::AwaitVcAck, (int)w.phase());
        fb.vc_open_ack = true;
        (void)loop.step(1000, epoch_at(6, 0), fb, nullptr, nullptr);
        TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::StartPc, (int)w.phase());
        const int64_t epoch = correction == 0 ? epoch_at(6, 31) :
            correction == 1 ? epoch_at(5, 59) :
            correction == 3 ? epoch_at(6, 29) + 55 : epoch_at(6, 0);
        const irr_time_us now = correction == 2 ? INT64_C(1800000000) : 2000;
        WcCommand cmd = loop.step(now, epoch, fb, nullptr, nullptr);
        TEST_ASSERT_EQUAL_INT((int)WcCmdKind::VcClose, (int)cmd.kind);
        TEST_ASSERT_NOT_EQUAL((int)WcCmdKind::PcStart, (int)cmd.kind);
    }
}

static void test_schedule_preview_tracks_the_execution_claim_without_mutation(void)
{
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    WateringLoop loop(c, s, w);
    commission(c, s);
    WateringEntry e = moisture_entry_with_window();
    e.moisture_enabled = false;
    TEST_ASSERT_TRUE(loop.addEntry(e));
    int64_t occurrence = -1, close = -1;
    TEST_ASSERT_TRUE(loop.nextScheduledOccurrence(0, epoch_at(5, 59), &occurrence, &close));
    TEST_ASSERT_EQUAL_INT64(epoch_at(6, 0), occurrence);
    TEST_ASSERT_EQUAL_INT64(epoch_at(6, 30), close);
    TEST_ASSERT_EQUAL_UINT32(0, loop.schedulesClaimed());
    TEST_ASSERT_FALSE(w.hasQueuedWork());
    Feedback fb;
    (void)loop.step(0, epoch_at(6, 0), fb, nullptr, nullptr);
    TEST_ASSERT_EQUAL_UINT32(1, loop.schedulesClaimed());
    TEST_ASSERT_TRUE(loop.nextScheduledOccurrence(0, epoch_at(6, 0), &occurrence, &close));
    TEST_ASSERT_EQUAL_INT64(epoch_at(6, 0) + 86400, occurrence);
    int64_t before = occurrence;
    TEST_ASSERT_FALSE(loop.nextScheduledOccurrence(1, epoch_at(6, 0), &occurrence, &close));
    TEST_ASSERT_EQUAL_INT64(before, occurrence);

    WateringLoop gate(c, s, w);
    e.moisture_enabled = true;
    TEST_ASSERT_TRUE(gate.addEntry(e));
    TEST_ASSERT_FALSE(gate.nextScheduledOccurrence(0, epoch_at(6, 0), &occurrence, &close));
}

static void test_schedule_preview_pending_scan_is_read_only_and_resumes_on_tick(void)
{
    CommissioningCoordinator c; DeviceSupervisor s(c); WateringCoordinator w(c,s);
    WateringLoop loop(c,s,w); commission(c,s);
    auto e=moisture_entry_with_window(); e.moisture_enabled=false;
    TEST_ASSERT_TRUE(loop.addEntry(e));
    Feedback fb;
    const int64_t start=epoch_at(5,59);
    const int64_t later=start+static_cast<int64_t>(IRR_SCHEDULER_SCAN_DAYS_PER_ADVANCE+10)*86400;
    (void)loop.step(0,start,fb,nullptr,nullptr);
    (void)loop.step(10,later,fb,nullptr,nullptr);
    unsigned char before[sizeof(loop)]; std::memcpy(before,&loop,sizeof(loop));
    int64_t occurrence=-7,close=-8;
    for(unsigned i=0;i<3;++i) {
        TEST_ASSERT_FALSE(loop.nextScheduledOccurrence(0,later,&occurrence,&close));
        TEST_ASSERT_EQUAL_INT64(-7,occurrence); TEST_ASSERT_EQUAL_INT64(-8,close);
    }
    TEST_ASSERT_EQUAL_MEMORY(before,&loop,sizeof(loop));
    TEST_ASSERT_EQUAL_UINT32(0,loop.schedulesClaimed());
    (void)loop.step(20,later,fb,nullptr,nullptr);
    TEST_ASSERT_TRUE(loop.nextScheduledOccurrence(0,later,&occurrence,&close));
    TEST_ASSERT_EQUAL_INT64(later+60,occurrence);
    TEST_ASSERT_EQUAL_INT64(occurrence+1800,close);
}

static void test_invalid_selected_recurrence_is_not_installed(void)
{
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    WateringLoop loop(c, s, w);
    const WateringEntry valid = moisture_entry_with_window();
    WateringEntry e = valid;
    e.schedule.hour = 24;
    TEST_ASSERT_FALSE(loop.addEntry(e));
    e = valid;
    e.schedule.window_minutes = 0;
    TEST_ASSERT_FALSE(loop.addEntry(e));
    e = valid;
    e.schedule.kind = IRR_RECUR_MONTHLY;
    e.schedule.day_of_month = 32;
    TEST_ASSERT_FALSE(loop.addEntry(e));
    e = valid;
    e.schedule.kind = IRR_RECUR_N_DAYS;
    e.schedule.n_days = 14;
    e.schedule.anchor_epoch = -1;
    TEST_ASSERT_FALSE(loop.addEntry(e));
    e = valid;
    e.schedule.kind = IRR_RECUR_WEEKLY;
    e.schedule.weekday_mask = 128;
    TEST_ASSERT_FALSE(loop.addEntry(e));
    TEST_ASSERT_EQUAL_size_t(0, loop.entryCount());
    TEST_ASSERT_TRUE(loop.addEntry(valid));
}

static void test_infeasible_window_does_not_claim_or_consume_moisture_dose(void)
{
    for (unsigned moisture = 0; moisture < 2; ++moisture) {
        CommissioningCoordinator c;
        DeviceSupervisor s(c);
        WateringCoordinator w(c, s);
        WateringLoop loop(c, s, w);
        commission(c, s);
        WateringEntry e = moisture_entry_with_window();
        e.moisture_enabled = moisture != 0;
        e.schedule.window_minutes = 1;
        e.deadline_us = 120000000; /* bounded but cannot fit the one-minute window */
        TEST_ASSERT_TRUE(loop.addEntry(e));
        Feedback fb;
        irr_telemetry_t sample{};
        sample.value = 100;
        sample.quality = IRR_QUALITY_VALID;
        (void)loop.step(0, epoch_at(6, 0), fb, test_moisture_fn, &sample);
        TEST_ASSERT_EQUAL_UINT32(0, loop.schedulesClaimed());
        TEST_ASSERT_EQUAL_UINT32(0, loop.dosesReleased());
        TEST_ASSERT_FALSE(w.active());
        TEST_ASSERT_FALSE(w.hasQueuedWork());
    }
}

static void test_sensor_binding_is_explicit_and_independent_of_delivery_vc(void)
{
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    WateringLoop loop(c, s, w);
    commission(c, s);
    WateringEntry e = moisture_entry_with_window();
    e.schedule_enabled = false;
    e.moisture_sensor_serial = 0;
    TEST_ASSERT_FALSE(loop.addEntry(e));
    e.moisture_sensor_serial = 3; /* dry sensor 3 controls watering VC 1 */
    TEST_ASSERT_TRUE(loop.addEntry(e));
    const int64_t permille[4] = {0, 900, 0, 100};
    Feedback fb;
    (void)loop.step(0, epoch_at(6, 0), fb, test_per_vc_moisture_fn, (void *)permille);
    TEST_ASSERT_EQUAL_UINT32(1, loop.dosesReleased());
    TEST_ASSERT_EQUAL_UINT32(1, w.current().vc_serial);
}

static void test_old_sensor_acquisition_is_not_refreshed_by_lookup(void)
{
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    WateringLoop loop(c, s, w);
    commission(c, s);
    WateringEntry e = moisture_entry_with_window();
    e.schedule_enabled = false;
    TEST_ASSERT_TRUE(loop.addEntry(e));
    irr_telemetry_t sample{};
    sample.value = 100;
    sample.quality = IRR_QUALITY_VALID;
    Feedback fb;
    const irr_time_us now = e.moisture.max_sample_age_us + 1;
    s.noteLink(1, true, now);
    s.noteLink(2, true, now);
    (void)loop.step(now, epoch_at(6, 0), fb, test_moisture_fn, &sample);
    TEST_ASSERT_EQUAL_UINT32(0, loop.dosesReleased());
    TEST_ASSERT_FALSE(w.hasQueuedWork());
    TEST_ASSERT_FALSE(w.active());
    sample.timestamp_us = now;
    (void)loop.step(now, epoch_at(6, 0), fb, test_moisture_fn, &sample);
    TEST_ASSERT_EQUAL_UINT32(1, loop.dosesReleased());
    TEST_ASSERT_EQUAL_UINT64(1, w.current().operation_id);
}

static void test_policy_edits_rearm_and_suspension_preserve_work(void)
{
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    WateringLoop loop(c, s, w);
    commission(c, s);
    WateringEntry e = moisture_entry_with_window();
    e.schedule_enabled = false;
    TEST_ASSERT_TRUE(loop.addEntry(e));
    irr_telemetry_t sample{};
    sample.value = 900;
    sample.quality = IRR_QUALITY_VALID;
    Feedback fb;
    (void)loop.step(0, epoch_at(6, 0), fb, test_moisture_fn, &sample);
    irr_moisture_t state;
    TEST_ASSERT_TRUE(loop.moistureState(0, state));
    TEST_ASSERT_EQUAL(IRR_MOISTURE_TARGET_REACHED, state.state);
    irr_moisture_config_t cfg = e.moisture;
    cfg.campaign_cap_ul *= 2;
    TEST_ASSERT_TRUE(loop.reconfigureMoisture(0, cfg, 0));
    sample.value = 100;
    (void)loop.step(0, epoch_at(6, 0), fb, test_moisture_fn, &sample);
    TEST_ASSERT_EQUAL_UINT32(0, loop.dosesReleased());
    TEST_ASSERT_TRUE(loop.moistureState(0, state));
    irr_moisture_t before = state;
    cfg.max_sample_age_us = 0;
    TEST_ASSERT_FALSE(loop.reconfigureMoisture(0, cfg, 0));
    TEST_ASSERT_TRUE(loop.moistureState(0, state));
    TEST_ASSERT_EQUAL_MEMORY(&before, &state, sizeof(state));
    TEST_ASSERT_FALSE(loop.moistureState(1, state));
    TEST_ASSERT_EQUAL_MEMORY(&before, &state, sizeof(state));
    TEST_ASSERT_TRUE(loop.rearmMoisture(0, 0));
    (void)loop.step(0, epoch_at(6, 0), fb, test_moisture_fn, &sample);
    TEST_ASSERT_EQUAL_UINT32(1, loop.dosesReleased());
    TEST_ASSERT_FALSE(loop.reconfigureMoisture(0, e.moisture, 1));
    TEST_ASSERT_FALSE(loop.rearmMoisture(0, 1));
    loop.setAutomaticAdmissionEnabled(false);
    fb.vc_open_ack = true;
    (void)loop.step(1, epoch_at(6, 0), fb, test_moisture_fn, &sample);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStart,
        (int)loop.step(2, epoch_at(6, 0), fb, test_moisture_fn, &sample).kind);
    w.abortAll(3);
    TEST_ASSERT_EQUAL_INT((int)WcCmdKind::PcStop,
        (int)loop.step(3, epoch_at(6, 0), fb, test_moisture_fn, &sample).kind);
    TEST_ASSERT_EQUAL_UINT32(1, loop.dosesReleased());
}

static void test_soak_edit_after_completion_cannot_release_early(void)
{
    CommissioningCoordinator c;
    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    WateringLoop loop(c, s, w);
    commission(c, s);
    WateringEntry e = moisture_entry_with_window();
    e.schedule_enabled = false;
    TEST_ASSERT_TRUE(loop.addEntry(e));
    Harness h;
    h.init();
    h.pc_target_ul = 5000;
    h.pc_deadline = 10000000;
    h.pc_permit = 3000000;
    irr_telemetry_t sample{};
    sample.value = 100;
    sample.quality = IRR_QUALITY_VALID;
    drive_loop(loop, w, h, epoch_at(6, 0), test_moisture_fn, &sample, 100);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Done, (int)w.phase());
    loop.trackPending(1000000);
    e.moisture.soak_minutes = 0;
    TEST_ASSERT_TRUE(loop.reconfigureMoisture(0, e.moisture, 1000000));
    sample.timestamp_us = 1000000;
    (void)loop.step(1000000, epoch_at(6, 0), h.feedback(1000000), test_moisture_fn, &sample);
    TEST_ASSERT_EQUAL_UINT32(1, loop.dosesReleased());
    irr_moisture_t state;
    TEST_ASSERT_TRUE(loop.moistureState(0, state));
    TEST_ASSERT_EQUAL(IRR_MOISTURE_AWAITING_SOAK, state.state);
    TEST_ASSERT_EQUAL_INT64(INT64_C(1800000000), state.soak_duration_us);
}

static void test_terminal_observation_survives_an_invalid_time_step(void)
{
    const irr_time_us invalid_times[] = {-1, IRR_TIME_NEVER, 0};
    for (irr_time_us invalid : invalid_times) {
        CommissioningCoordinator c;
        DeviceSupervisor s(c);
        WateringCoordinator w(c, s);
        WateringLoop loop(c, s, w);
        commission(c, s);
        WateringEntry e = moisture_entry_with_window();
        e.schedule_enabled = false;
        TEST_ASSERT_TRUE(loop.addEntry(e));
        Harness h;
        h.init();
        h.pc_target_ul = 5000;
        h.pc_deadline = 10000000;
        h.pc_permit = 3000000;
        irr_telemetry_t sample{};
        sample.value = 100;
        sample.quality = IRR_QUALITY_VALID;
        drive_loop(loop, w, h, epoch_at(6, 0), test_moisture_fn, &sample, 100);
        TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Done, (int)w.phase());
        (void)loop.step(invalid, epoch_at(6, 0), h.feedback(100000), test_moisture_fn, &sample);
        (void)loop.step(1000000, epoch_at(6, 0), h.feedback(1000000), test_moisture_fn, &sample);
        TEST_ASSERT_TRUE(loop.reconfigureMoisture(0, e.moisture, 1000000));
        irr_moisture_t state;
        TEST_ASSERT_TRUE(loop.moistureState(0, state));
        TEST_ASSERT_EQUAL(IRR_MOISTURE_AWAITING_SOAK, state.state);
        TEST_ASSERT_EQUAL_UINT64(5000, state.reserved_ul);
        TEST_ASSERT_EQUAL_UINT32(1, loop.dosesReleased());
    }
}

static void test_prepared_dose_edit_preserves_claim_and_unrelated_entry(void)
{
    CommissioningCoordinator c; DeviceSupervisor s(c); WateringCoordinator w(c, s);
    WateringLoop loop(c, s, w); commission(c, s);
    auto e = moisture_entry_with_window();
    e.zone_id = 42; e.moisture_enabled = false; e.moisture_sensor_serial = 0;
    TEST_ASSERT_TRUE(loop.addEntry(e));
    Harness h; h.init(); h.pc_target_ul = 5000; h.pc_deadline = 10000000; h.pc_permit = 3000000;
    drive_loop(loop, w, h, epoch_at(6, 0), nullptr, nullptr, 100);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Done, (int)w.phase());
    TEST_ASSERT_EQUAL_UINT32(1, loop.schedulesClaimed());
    (void)w.step(100000, h.feedback(100000));
    e.volume_ul = 7000;
    TEST_ASSERT_TRUE(loop.prepareConfiguration(42, &e, 100000));
    TEST_ASSERT_EQUAL_UINT64(5000, loop.entry(0).volume_ul); /* not yet effective */
    loop.applyPreparedConfiguration();
    TEST_ASSERT_EQUAL_UINT64(7000, loop.entry(0).volume_ul);
    int64_t occurrence;
    TEST_ASSERT_TRUE(loop.nextScheduledOccurrence(0, epoch_at(6, 0), &occurrence, nullptr));
    TEST_ASSERT_TRUE(occurrence > epoch_at(6, 0));
    auto other = e; other.zone_id = 43; other.destination = 1;
    other.schedule_enabled = false;
    TEST_ASSERT_TRUE(loop.prepareConfiguration(43, &other, 100000));
    loop.applyPreparedConfiguration();
    TEST_ASSERT_EQUAL_UINT32(2, loop.entryCount());
    TEST_ASSERT_TRUE(loop.prepareConfiguration(43, nullptr, 100000));
    loop.applyPreparedConfiguration();
    TEST_ASSERT_EQUAL_UINT32(1, loop.entryCount());
    TEST_ASSERT_EQUAL_UINT32(1, loop.schedulesClaimed());
    TEST_ASSERT_EQUAL_UINT64(5000, loop.accounted(0));
    TEST_ASSERT_TRUE(loop.nextScheduledOccurrence(0, epoch_at(6, 0), &occurrence, nullptr));
    TEST_ASSERT_TRUE(occurrence > epoch_at(6, 0));
    e.schedule.minute = 1;
    TEST_ASSERT_FALSE(loop.prepareConfiguration(42, &e, 100000));
    TEST_ASSERT_EQUAL_INT(0, loop.entry(0).schedule.minute);
}

static void test_prepared_moisture_edit_retains_soak_budget_and_suspension(void)
{
    CommissioningCoordinator c; DeviceSupervisor s(c); WateringCoordinator w(c, s);
    WateringLoop loop(c, s, w); commission(c, s);
    auto e = moisture_entry_with_window(); e.zone_id = 42;
    TEST_ASSERT_TRUE(loop.addEntry(e));
    Harness h; h.init(); h.pc_target_ul = 5000; h.pc_deadline = 10000000; h.pc_permit = 3000000;
    irr_telemetry_t sample{}; sample.value = 100; sample.quality = IRR_QUALITY_VALID;
    drive_loop(loop, w, h, epoch_at(6, 0), test_moisture_fn, &sample, 100);
    TEST_ASSERT_EQUAL_INT((int)DeliveryPhase::Done, (int)w.phase());
    loop.trackPending(100000);
    (void)w.step(100000, h.feedback(100000));
    irr_moisture_t before, after;
    TEST_ASSERT_TRUE(loop.moistureState(0, before));
    loop.setAutomaticAdmissionEnabled(false);
    e.volume_ul = 6000; e.moisture.dose_ul = 6000; e.moisture.soak_minutes = 1;
    TEST_ASSERT_TRUE(loop.prepareConfiguration(42, &e, 100000));
    loop.applyPreparedConfiguration();
    TEST_ASSERT_FALSE(loop.automaticAdmissionEnabled());
    TEST_ASSERT_TRUE(loop.moistureState(0, after));
    TEST_ASSERT_EQUAL_UINT64(before.reserved_ul, after.reserved_ul);
    TEST_ASSERT_EQUAL_UINT64(before.campaign_ul, after.campaign_ul);
    TEST_ASSERT_EQUAL_UINT32(before.campaign_doses, after.campaign_doses);
    TEST_ASSERT_EQUAL_INT64(before.soak_duration_us, after.soak_duration_us);
    TEST_ASSERT_EQUAL_INT(before.state, after.state);
    TEST_ASSERT_EQUAL_UINT32(1, loop.dosesReleased());
    e.moisture_enabled = false;
    TEST_ASSERT_FALSE(loop.prepareConfiguration(42, &e, 100000));
    TEST_ASSERT_FALSE(loop.prepareConfiguration(42, nullptr, 100000));
}

static void test_prepared_moisture_edit_does_not_clear_target_latch(void)
{
    CommissioningCoordinator c; DeviceSupervisor s(c); WateringCoordinator w(c, s);
    WateringLoop loop(c, s, w); commission(c, s);
    auto e = moisture_entry_with_window(); e.zone_id = 42;
    TEST_ASSERT_TRUE(loop.addEntry(e));
    irr_telemetry_t sample{}; sample.value = 900; sample.quality = IRR_QUALITY_VALID;
    Feedback fb;
    loop.step(0, epoch_at(6, 0), fb, test_moisture_fn, &sample);
    irr_moisture_t state;
    TEST_ASSERT_TRUE(loop.moistureState(0, state));
    TEST_ASSERT_EQUAL_INT(IRR_MOISTURE_TARGET_REACHED, state.state);
    e.volume_ul = 6000; e.moisture.dose_ul = 6000;
    TEST_ASSERT_TRUE(loop.prepareConfiguration(42, &e, 1000));
    loop.applyPreparedConfiguration();
    TEST_ASSERT_TRUE(loop.moistureState(0, state));
    TEST_ASSERT_EQUAL_INT(IRR_MOISTURE_TARGET_REACHED, state.state);
    e.moisture_sensor_serial = 99;
    TEST_ASSERT_FALSE(loop.prepareConfiguration(42, &e, 1000));
    TEST_ASSERT_EQUAL_UINT32(1, loop.entry(0).moisture_sensor_serial);
}

static void test_prepared_volume_ceiling_blocks_actual_request(void)
{
    CommissioningCoordinator c; DeviceSupervisor s(c); WateringCoordinator w(c, s);
    WateringLoop loop(c, s, w); commission(c, s);
    auto e = moisture_entry_with_window(); e.zone_id = 42;
    e.volume_limit_ul = 4000;
    TEST_ASSERT_FALSE(loop.prepareConfiguration(42, &e, 0));
    e.volume_limit_ul = 5000;
    e.moisture.dose_ul = 6000;
    TEST_ASSERT_TRUE(loop.prepareConfiguration(42, &e, 0));
    loop.discardPreparedConfiguration();
    TEST_ASSERT_EQUAL_UINT32(0, loop.entryCount());
    TEST_ASSERT_TRUE(loop.prepareConfiguration(42, &e, 0));
    loop.applyPreparedConfiguration();
    TEST_ASSERT_EQUAL_UINT32(1, loop.entryCount());
    irr_telemetry_t sample{}; sample.value = 100; sample.quality = IRR_QUALITY_VALID;
    Feedback fb;
    loop.step(0, epoch_at(6, 0), fb, test_moisture_fn, &sample);
    TEST_ASSERT_EQUAL_UINT32(0, loop.dosesReleased());
    TEST_ASSERT_EQUAL_UINT32(0, loop.schedulesClaimed());
    TEST_ASSERT_FALSE(w.active());
}

static void fixture_policy_number(uint8_t *out, uint64_t value, unsigned length)
{
    for (unsigned i = 0; i < length; ++i) out[i] = uint8_t(value >> (8 * i));
}

static void test_offline_policy_codec_is_configuration_aware_and_read_only(void)
{
    WateringLoop::PolicyValidationWorkspace workspace{};
    workspace.count = 1;
    auto &entry = workspace.entries[0];
    entry.zone_id = 1;
    entry.schedule_enabled = true;
    uint8_t bytes[80]{};
    bytes[0] = 1; bytes[1] = 1;
    fixture_policy_number(bytes + 2, 1, 8);
    std::memset(bytes + 10, 0xff, 24); // no claimed/scanned/pending occurrence
    auto codec = WateringLoop::policyValidationCodec();
    uint8_t original[sizeof(workspace)];
    std::memcpy(original, &workspace, sizeof(workspace));
    TEST_ASSERT_TRUE(codec(&workspace, bytes, sizeof(bytes), false));
    TEST_ASSERT_TRUE(codec(&workspace, bytes, sizeof(bytes), false));
    TEST_ASSERT_FALSE(codec(&workspace, bytes, sizeof(bytes), true));
    TEST_ASSERT_EQUAL_MEMORY(original, &workspace, sizeof(workspace));
    bytes[1] = 3; // evidence-free old modes do not poison legitimate later edits
    TEST_ASSERT_TRUE(codec(&workspace, bytes, sizeof(bytes), false));
    bytes[1] = 7; // evaluated old moisture policy must never be discarded
    TEST_ASSERT_FALSE(codec(&workspace, bytes, sizeof(bytes), false));
    bytes[1] = 1;
    TEST_ASSERT_TRUE(codec(&workspace, bytes, sizeof(bytes), false));
    fixture_policy_number(bytes + 2, 99, 8); // deleted-zone evidence remains retained
    TEST_ASSERT_TRUE(codec(&workspace, bytes, sizeof(bytes), false));
    bytes[0] = 2;
    TEST_ASSERT_FALSE(codec(&workspace, bytes, sizeof(bytes), false));
    TEST_ASSERT_EQUAL_MEMORY(original, &workspace, sizeof(workspace));
    workspace.count = WateringLoop::kMaxEntries + 1;
    bytes[0] = 1;
    TEST_ASSERT_FALSE(codec(&workspace, bytes, sizeof(bytes), false));
}

static void test_offline_policy_codec_validates_moisture_restoration(void)
{
    WateringLoop::PolicyValidationWorkspace workspace{};
    workspace.count = 1;
    auto &entry = workspace.entries[0];
    entry.zone_id = 1; entry.schedule_enabled = true; entry.moisture_enabled = true;
    entry.moisture = {10, 100, 200, 600, 1, 1000000, 1000, 100, 10, 0};
    uint8_t bytes[80]{};
    bytes[0] = 1; bytes[1] = 3;
    fixture_policy_number(bytes + 2, 1, 8);
    std::memset(bytes + 10, 0xff, 24);
    fixture_policy_number(bytes + 38, 10, 8);
    fixture_policy_number(bytes + 46, 1, 4);
    fixture_policy_number(bytes + 50, 10, 8);
    fixture_policy_number(bytes + 58, 1, 4);
    bytes[62] = IRR_MOISTURE_AWAITING_SOAK;
    fixture_policy_number(bytes + 63, 60000000, 8);
    fixture_policy_number(bytes + 71, 1000, 8);
    auto codec = WateringLoop::policyValidationCodec();
    TEST_ASSERT_TRUE(codec(&workspace, bytes, sizeof(bytes), false));
    entry.moisture.daily_cap_ul = 0;
    TEST_ASSERT_FALSE(codec(&workspace, bytes, sizeof(bytes), false));
}

static void test_pure_configuration_projection_uses_explicit_registry(void)
{
    CommissioningCoordinator registry;
    TEST_ASSERT_TRUE(registry.addDevice(100, DeviceRole::Pc, 2));
    TEST_ASSERT_TRUE(registry.addDevice(1, DeviceRole::Vc, 1));
    TEST_ASSERT_TRUE(registry.bindDestination(1, 0));
    TEST_ASSERT_TRUE(registry.bindZone(1, 0, 100, 1, 0));
    irr_config_zone_t zone{};
    zone.id = 1; zone.pc_serial = 100; zone.vc_serial = 1; zone.soil_serial = 1;
    zone.network = IRR_NETWORK_TRUNK; zone.plant_count = 4;
    zone.enabled = 1;
    zone.policy = IRR_CONFIG_SCHEDULE; zone.basis = IRR_CONFIG_PER_PLANT;
    zone.dose_ul = 50000; zone.volume_limit_ul = 1000000; zone.max_runtime_us = 60000000;
    WateringEntry entry{};
    TEST_ASSERT_TRUE(CcuRuntime::projectConfiguration(zone, 2, registry, entry));
    TEST_ASSERT_EQUAL_UINT64(200000, entry.volume_ul);
    TEST_ASSERT_EQUAL_UINT32(2, entry.config_revision);
    TEST_ASSERT_FALSE(registry.find(100)->armed);
    TEST_ASSERT_FALSE(registry.find(1)->armed);
    TEST_ASSERT_FALSE(CcuRuntime::projectConfiguration(zone, uint64_t(UINT32_MAX) + 1, registry, entry));
    zone.dose_ul = UINT64_MAX;
    TEST_ASSERT_FALSE(CcuRuntime::projectConfiguration(zone, 2, registry, entry));
    zone.dose_ul = 50000; zone.pc_serial = 101;
    TEST_ASSERT_FALSE(CcuRuntime::projectConfiguration(zone, 2, registry, entry));
}

static void test_clean_policy_flush_restores_caps_and_soak_from_media_bytes(void)
{
    uint8_t image[4096], digest[32];
    memset(image, 0xff, sizeof(image));
    const auto entry = [] {
        auto e = moisture_entry_with_window();
        e.zone_id = 42;
        e.schedule_enabled = false;
        return e;
    }();
    irr_moisture_t before{};
    {
        CommissioningCoordinator c; DeviceSupervisor s(c); WateringCoordinator w(c, s);
        WateringLoop loop(c, s, w); commission(c, s);
        TEST_ASSERT_TRUE(loop.addEntry(entry));
        Harness h; h.init(); h.pc_target_ul = 5000;
        h.pc_deadline = 10000000; h.pc_permit = 3000000;
        irr_telemetry_t sample{}; sample.value = 100; sample.quality = IRR_QUALITY_VALID;
        drive_loop(loop, w, h, epoch_at(6, 0), test_moisture_fn, &sample, 100);
        loop.trackPending(100000);
        TEST_ASSERT_FALSE(loop.pendingPolicy());
        TEST_ASSERT_TRUE(loop.moistureState(0, before));
        TEST_ASSERT_EQUAL_INT(IRR_MOISTURE_AWAITING_SOAK, before.state);
        (void)w.step(100000, h.feedback(100000));
        irr_media_t media; irr_media_init(&media, IRR_MEDIA_FRAM, image, sizeof(image), 1);
        irr_operation_store_t store; irr_operation_store_init(&store, &media, 0, sizeof(image));
        TEST_ASSERT_TRUE(irr_operation_store_set_policy_callback(&store, WateringLoop::policyRecord, &loop));
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_recover(&store));
        TEST_ASSERT_TRUE(w.attachOperationStore(&store));
        TEST_ASSERT_TRUE(loop.flushCleanPolicy(100000, digest));
        TEST_ASSERT_EQUAL_UINT32(1, store.journal.count);
    }
    uint8_t restored[sizeof(image)]; memcpy(restored, image, sizeof(image));
    irr_media_t media; irr_media_init(&media, IRR_MEDIA_FRAM, restored, sizeof(restored), 1);
    irr_operation_store_t store; irr_operation_store_init(&store, &media, 0, sizeof(restored));
    CommissioningCoordinator c; DeviceSupervisor s(c); WateringCoordinator w(c, s);
    WateringLoop loop(c, s, w); commission(c, s);
    TEST_ASSERT_TRUE(loop.addEntry(entry));
    TEST_ASSERT_TRUE(irr_operation_store_set_policy_callback(&store, WateringLoop::policyRecord, &loop));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_recover(&store));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_visit_policy(&store));
    w.attachOperationStore(&store);
    TEST_ASSERT_EQUAL_MEMORY(image, restored, sizeof(image));
    irr_moisture_t after{};
    TEST_ASSERT_TRUE(loop.moistureState(0, after));
    TEST_ASSERT_EQUAL_UINT64(before.reserved_ul, after.reserved_ul);
    TEST_ASSERT_EQUAL_UINT32(before.doses_reserved, after.doses_reserved);
    TEST_ASSERT_EQUAL_UINT64(before.campaign_ul, after.campaign_ul);
    TEST_ASSERT_EQUAL_UINT32(before.campaign_doses, after.campaign_doses);
    TEST_ASSERT_EQUAL_INT64(before.soak_duration_us, after.soak_duration_us);
    TEST_ASSERT_EQUAL_INT(before.state, after.state);
    uint8_t recovered_digest[32];
    TEST_ASSERT_TRUE(loop.retainedPolicyDigest(recovered_digest));
    TEST_ASSERT_EQUAL_MEMORY(digest, recovered_digest, sizeof(digest));
    TEST_ASSERT_TRUE(loop.flushCleanPolicy(0, recovered_digest));
    TEST_ASSERT_EQUAL_MEMORY(digest, recovered_digest, sizeof(digest));
    TEST_ASSERT_EQUAL_UINT32(2, store.journal.count);
}

static void test_clean_policy_digest_binds_count_and_semantics_not_insertion_order(void)
{
    uint8_t digests[3][32];
    for (unsigned variant = 0; variant < 3; ++variant) {
        uint8_t bytes[2048]; memset(bytes, 0xff, sizeof(bytes));
        irr_media_t media; irr_media_init(&media, IRR_MEDIA_FRAM, bytes, sizeof(bytes), 1);
        irr_operation_store_t store; irr_operation_store_init(&store, &media, 0, sizeof(bytes));
        CommissioningCoordinator c; DeviceSupervisor s(c); WateringCoordinator w(c, s);
        WateringLoop loop(c, s, w); commission(c, s); w.attachOperationStore(&store);
        TEST_ASSERT_TRUE(irr_operation_store_set_policy_callback(&store, WateringLoop::policyRecord, &loop));
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_recover(&store));
        auto e = moisture_entry_with_window(); e.moisture_enabled = false;
        e.zone_id = variant == 1 ? 43 : 42;
        e.destination = e.zone_id == 43 ? 1 : 0;
        TEST_ASSERT_TRUE(loop.addEntry(e));
        if (variant != 2) {
            e.zone_id = variant == 1 ? 42 : 43;
            e.destination = e.zone_id == 43 ? 1 : 0;
            TEST_ASSERT_TRUE(loop.addEntry(e));
        }
        TEST_ASSERT_TRUE(loop.flushCleanPolicy(0, digests[variant]));
        TEST_ASSERT_EQUAL_UINT32(variant == 2 ? 1 : 2, store.journal.count);
    }
    TEST_ASSERT_EQUAL_MEMORY(digests[0], digests[1], 32);
    TEST_ASSERT_NOT_EQUAL(0, memcmp(digests[0], digests[2], 32));
}

static void test_clean_policy_flush_refuses_pending_moisture_and_faults_fence_policy(void)
{
    for (unsigned pending = 0; pending < 2; ++pending) {
        uint8_t bytes[4096]; memset(bytes, 0xff, sizeof(bytes));
        irr_media_t media; irr_media_init(&media, IRR_MEDIA_FRAM, bytes, sizeof(bytes), 1);
        irr_operation_store_t store; irr_operation_store_init(&store, &media, 0, sizeof(bytes));
        CommissioningCoordinator c; DeviceSupervisor s(c); WateringCoordinator w(c, s);
        WateringLoop loop(c, s, w); commission(c, s); w.attachOperationStore(&store);
        TEST_ASSERT_TRUE(irr_operation_store_set_policy_callback(&store, WateringLoop::policyRecord, &loop));
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_recover(&store));
        auto e = moisture_entry_with_window(); e.zone_id = 42; e.schedule_enabled = false;
        TEST_ASSERT_TRUE(loop.addEntry(e));
        if (pending) {
            irr_telemetry_t sample{}; sample.value = 100; sample.quality = IRR_QUALITY_VALID;
            (void)loop.step(0, epoch_at(6, 0), Feedback{}, test_moisture_fn, &sample);
            TEST_ASSERT_TRUE(loop.pendingPolicy());
        } else media.fault.fail_sync = true;
        const auto head = store.journal.head;
        uint8_t digest[32]; memset(digest, 0xa5, sizeof(digest));
        TEST_ASSERT_FALSE(loop.flushCleanPolicy(0, digest));
        for (uint8_t byte : digest) TEST_ASSERT_EQUAL_HEX8(0xa5, byte);
        if (pending) TEST_ASSERT_EQUAL_UINT32(head, store.journal.head);
        else {
            TEST_ASSERT_FALSE(loop.policyReady());
            TEST_ASSERT_FALSE(store.ready);
            TEST_ASSERT_FALSE(loop.retainedPolicyDigest(digest));
        }
    }
}

static WateringEntry scheduled_entry()
{
    auto e = moisture_entry_with_window();
    e.zone_id = 42; e.moisture_enabled = false; e.moisture_sensor_serial = 0;
    return e;
}

static void test_schedule_cold_reconstruction_and_claim_only_crash(void)
{
    uint8_t image[4096]; memset(image, 0xff, sizeof(image));
    uint32_t claim_end = 0;
    {
        irr_media_t media; irr_media_init(&media, IRR_MEDIA_FRAM, image, sizeof(image), 1);
        irr_operation_store_t store; irr_operation_store_init(&store, &media, 0, sizeof(image));
        CommissioningCoordinator c; DeviceSupervisor s(c); WateringCoordinator w(c, s);
        WateringLoop loop(c, s, w); commission(c, s);
        TEST_ASSERT_TRUE(loop.addEntry(scheduled_entry()));
        TEST_ASSERT_TRUE(irr_operation_store_set_policy_callback(&store, WateringLoop::policyRecord, &loop));
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_recover(&store));
        TEST_ASSERT_TRUE(w.attachOperationStore(&store));
        Feedback fb;
        (void)loop.step(0, epoch_at(6, 0), fb, nullptr, nullptr);
        TEST_ASSERT_EQUAL_UINT32(1, loop.schedulesClaimed());
        /* Verify journal ordering using actual encoded frames, not RAM state. */
        uint32_t offset = 0;
        unsigned policies = 0;
        while (offset < store.journal.head) {
            uint64_t seq; uint8_t kind, payload[IRR_JOURNAL_MAX_PAYLOAD], length;
            const uint32_t frame = irr_journal_decode(image + offset, store.journal.head - offset,
                &seq, &kind, payload, &length);
            TEST_ASSERT_TRUE(frame != 0);
            if (kind == IRR_JOURNAL_KIND_OP_POLICY) {
                TEST_ASSERT_EQUAL_UINT8(2, payload[0]);
                TEST_ASSERT_EQUAL_UINT8(WateringLoop::kPolicyV2Bytes, length);
                ++policies;
                if (policies == 2) claim_end = offset + frame;
            }
            if (kind == IRR_JOURNAL_KIND_OP_ADMIT) TEST_ASSERT_EQUAL_UINT32(2, policies);
            offset += frame;
        }
        TEST_ASSERT_TRUE(claim_end != 0);
    }
    for (unsigned variant = 0; variant < 4; ++variant) {
        uint8_t reopened[sizeof(image)]; memcpy(reopened, image, sizeof(image));
        if (variant != 0) memset(reopened + claim_end, 0xff, sizeof(reopened) - claim_end);
        irr_media_t media; irr_media_init(&media, IRR_MEDIA_FRAM, reopened, sizeof(reopened), 1);
        irr_operation_store_t store; irr_operation_store_init(&store, &media, 0, sizeof(reopened));
        CommissioningCoordinator c; DeviceSupervisor s(c); WateringCoordinator w(c, s);
        WateringLoop loop(c, s, w); commission(c, s);
        auto e = scheduled_entry();
        if (variant == 2) e.volume_ul = 7000;
        if (variant == 3) e.config_revision = 99; // unrelated/global owner revision
        TEST_ASSERT_TRUE(loop.addEntry(e));
        TEST_ASSERT_TRUE(irr_operation_store_set_policy_callback(&store, WateringLoop::policyRecord, &loop));
        TEST_ASSERT_EQUAL_UINT32(variant == 0 ? 1 : 0, irr_operation_store_recover(&store));
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, store.status);
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_visit_policy(&store));
        TEST_ASSERT_TRUE(w.attachOperationStore(&store));
        int64_t occurrence = -1;
        TEST_ASSERT_TRUE(loop.nextScheduledOccurrence(0, epoch_at(6, 5), &occurrence, nullptr));
        TEST_ASSERT_EQUAL_INT64(epoch_at(6, 0) + 86400, occurrence);
        const auto count = store.journal.count;
        Feedback fb;
        const auto cmd = loop.step(0, epoch_at(6, 5), fb, nullptr, nullptr);
        TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)cmd.kind);
        TEST_ASSERT_EQUAL_UINT32(0, loop.schedulesClaimed());
        TEST_ASSERT_FALSE(w.hasQueuedWork());
        TEST_ASSERT_EQUAL_UINT32(count, store.journal.count);
        if (variant != 0) {
            (void)loop.step(1, epoch_at(6, 0) + 86400, fb, nullptr, nullptr);
            TEST_ASSERT_EQUAL_UINT32(1, loop.schedulesClaimed());
        }
    }
}

static void test_schedule_semantics_reject_incompatible_restore(void)
{
    uint8_t image[2048]; memset(image, 0xff, sizeof(image));
    {
        irr_media_t media; irr_media_init(&media, IRR_MEDIA_FRAM, image, sizeof(image), 1);
        irr_operation_store_t store; irr_operation_store_init(&store, &media, 0, sizeof(image));
        CommissioningCoordinator c; DeviceSupervisor s(c); WateringCoordinator w(c, s);
        WateringLoop loop(c, s, w); commission(c, s);
        TEST_ASSERT_TRUE(loop.addEntry(scheduled_entry()));
        TEST_ASSERT_TRUE(irr_operation_store_set_policy_callback(&store, WateringLoop::policyRecord, &loop));
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_recover(&store));
        TEST_ASSERT_TRUE(w.attachOperationStore(&store));
        Feedback fb; (void)loop.step(0, epoch_at(5, 0), fb, nullptr, nullptr);
    }
    for (unsigned field = 0; field < 7; ++field) {
        uint8_t reopened[sizeof(image)]; memcpy(reopened, image, sizeof(image));
        irr_media_t media; irr_media_init(&media, IRR_MEDIA_FRAM, reopened, sizeof(reopened), 1);
        irr_operation_store_t store; irr_operation_store_init(&store, &media, 0, sizeof(reopened));
        CommissioningCoordinator c; DeviceSupervisor s(c); WateringCoordinator w(c, s);
        WateringLoop loop(c, s, w); commission(c, s);
        auto e = scheduled_entry();
        switch (field) {
        case 0: e.schedule.hour++; break;
        case 1: e.schedule.minute++; break;
        case 2: e.schedule.window_minutes++; break;
        case 3: e.schedule.kind = IRR_RECUR_WEEKLY; e.schedule.weekday_mask = 127; break;
        case 4: e.schedule.n_days = 7; break;
        case 5: e.schedule.anchor_epoch = 86400; break;
        case 6: e.moisture_enabled = true; e.moisture_sensor_serial = 1; break;
        }
        TEST_ASSERT_TRUE(loop.addEntry(e));
        TEST_ASSERT_TRUE(irr_operation_store_set_policy_callback(&store, WateringLoop::policyRecord, &loop));
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_recover(&store));
        TEST_ASSERT_NOT_EQUAL(IRR_OPERATION_STORE_OK, irr_operation_store_visit_policy(&store));
        TEST_ASSERT_FALSE(loop.policyReady());
        TEST_ASSERT_TRUE(w.attachOperationStore(&store));
        Feedback fb; TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None,
            (int)loop.step(0, epoch_at(6, 5), fb, nullptr, nullptr).kind);
        TEST_ASSERT_EQUAL_UINT32(0, loop.schedulesClaimed());
    }
}

static void test_schedule_scan_writes_only_exclusion_barriers(void)
{
    uint8_t image[2048]; memset(image, 0xff, sizeof(image));
    {
        irr_media_t media; irr_media_init(&media, IRR_MEDIA_FRAM, image, sizeof(image), 1);
        irr_operation_store_t store; irr_operation_store_init(&store, &media, 0, sizeof(image));
        CommissioningCoordinator c; DeviceSupervisor s(c); WateringCoordinator w(c, s);
        WateringLoop loop(c, s, w); commission(c, s);
        auto e = scheduled_entry(); e.volume_ul = 0; // no admission, even inside window
        TEST_ASSERT_TRUE(loop.addEntry(e));
        TEST_ASSERT_TRUE(irr_operation_store_set_policy_callback(&store, WateringLoop::policyRecord, &loop));
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_recover(&store));
        TEST_ASSERT_TRUE(w.attachOperationStore(&store));
        Feedback fb;
        for (int i = 0; i < 3600; ++i)
            (void)loop.step(i, epoch_at(5, 0) + i, fb, nullptr, nullptr);
        TEST_ASSERT_EQUAL_UINT32(1, store.journal.count);
        (void)loop.step(4000, epoch_at(6, 30), fb, nullptr, nullptr);
        TEST_ASSERT_EQUAL_UINT32(2, store.journal.count); // closed missed window is durable
        (void)loop.step(5000, epoch_at(6, 10), fb, nullptr, nullptr); // backward civil clock
        TEST_ASSERT_EQUAL_UINT32(2, store.journal.count);
        TEST_ASSERT_FALSE(loop.prepareConfiguration(42, nullptr, 5000));
    }
    irr_media_t media; irr_media_init(&media, IRR_MEDIA_FRAM, image, sizeof(image), 1);
    irr_operation_store_t store; irr_operation_store_init(&store, &media, 0, sizeof(image));
    CommissioningCoordinator c; DeviceSupervisor s(c); WateringCoordinator w(c, s);
    WateringLoop loop(c, s, w); commission(c, s);
    TEST_ASSERT_TRUE(loop.addEntry(scheduled_entry())); // changing dose does not clear exclusion
    TEST_ASSERT_TRUE(irr_operation_store_set_policy_callback(&store, WateringLoop::policyRecord, &loop));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_recover(&store));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_visit_policy(&store));
    TEST_ASSERT_TRUE(w.attachOperationStore(&store));
    Feedback fb;
    (void)loop.step(0, epoch_at(6, 10), fb, nullptr, nullptr);
    TEST_ASSERT_EQUAL_UINT32(0, loop.schedulesClaimed());
    int64_t occurrence;
    TEST_ASSERT_TRUE(loop.nextScheduledOccurrence(0, epoch_at(6, 10), &occurrence, nullptr));
    TEST_ASSERT_EQUAL_INT64(epoch_at(6, 0) + 86400, occurrence);
}

static void test_schedule_invalid_clocks_and_forged_admission_cannot_claim(void)
{
    CommissioningCoordinator c; DeviceSupervisor s(c); WateringCoordinator w(c, s);
    WateringLoop loop(c, s, w); commission(c, s);
    TEST_ASSERT_TRUE(loop.addEntry(scheduled_entry()));
    Feedback fb;
    (void)loop.step(-1, epoch_at(6, 0), fb, nullptr, nullptr);
    (void)loop.step(IRR_TIME_NEVER, epoch_at(6, 0), fb, nullptr, nullptr);
    (void)loop.step(100, -1, fb, nullptr, nullptr);
    (void)loop.step(99, epoch_at(6, 0), fb, nullptr, nullptr);
    TEST_ASSERT_EQUAL_UINT32(0, loop.schedulesClaimed());
    DeliveryRequest r;
    r.zone_id = 42; r.destination = 0; r.pc_serial = 2; r.vc_serial = 1;
    r.volume_ul = 5000; r.deadline = 10000000; r.pc_permit_us = 3000000;
    r.trigger = IRR_OP_TRIGGER_SCHEDULED;
    r.window_start_us = 100; r.window_close_us = 1800000000;
    r.civil_open_epoch_s = epoch_at(6, 0); r.civil_close_epoch_s = epoch_at(6, 30);
    TEST_ASSERT_FALSE(w.enqueue(r, 100)); // no authoritative policy evaluation
    TEST_ASSERT_EQUAL_UINT32(0, loop.schedulesClaimed());
    (void)loop.step(100, epoch_at(6, 0), fb, nullptr, nullptr);
    TEST_ASSERT_EQUAL_UINT32(1, loop.schedulesClaimed());
}

static void test_schedule_full_and_corrupt_journal_never_dispatch(void)
{
    for (unsigned corrupt = 0; corrupt < 2; ++corrupt) {
        uint8_t image[2048]; memset(image, 0xff, sizeof(image));
        const uint32_t capacity = corrupt ? sizeof(image) :
            IRR_JOURNAL_HEADER_SIZE + WateringLoop::kPolicyV2Bytes + IRR_JOURNAL_CRC_SIZE;
        irr_media_t media; irr_media_init(&media, IRR_MEDIA_FRAM, image, sizeof(image), 1);
        irr_operation_store_t store; irr_operation_store_init(&store, &media, 0, capacity);
        CommissioningCoordinator c; DeviceSupervisor s(c); WateringCoordinator w(c, s);
        WateringLoop loop(c, s, w); commission(c, s);
        TEST_ASSERT_TRUE(loop.addEntry(scheduled_entry()));
        TEST_ASSERT_TRUE(irr_operation_store_set_policy_callback(&store, WateringLoop::policyRecord, &loop));
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_recover(&store));
        TEST_ASSERT_TRUE(w.attachOperationStore(&store));
        Feedback fb;
        (void)loop.step(0, epoch_at(5, 0), fb, nullptr, nullptr);
        if (corrupt) {
            image[IRR_JOURNAL_HEADER_SIZE + 10] ^= 1;
            TEST_ASSERT_EQUAL_UINT32(0, irr_operation_store_recover(&store));
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_CORRUPT, store.status);
        }
        const auto cmd = loop.step(1, epoch_at(6, 0), fb, nullptr, nullptr);
        TEST_ASSERT_EQUAL_INT((int)WcCmdKind::None, (int)cmd.kind);
        if (!corrupt) TEST_ASSERT_FALSE(loop.policyReady());
        else TEST_ASSERT_FALSE(store.ready);
        TEST_ASSERT_EQUAL_UINT32(0, loop.schedulesClaimed());
        TEST_ASSERT_FALSE(w.hasQueuedWork());
    }
}

static void test_legacy_schedule_policy_imports_opaque_exclusion_barriers(void)
{
    uint8_t bytes[80]{}; bytes[0] = 1; bytes[1] = 5;
    fixture_policy_number(bytes + 2, 42, 8);
    fixture_policy_number(bytes + 10, epoch_at(6, 0), 8);
    fixture_policy_number(bytes + 18, epoch_at(6, 5), 8);
    fixture_policy_number(bytes + 26, UINT64_MAX, 8);
    uint8_t image[1024]; memset(image, 0xff, sizeof(image));
    {
        irr_media_t media; irr_media_init(&media, IRR_MEDIA_FRAM, image, sizeof(image), 1);
        irr_operation_store_t store; irr_operation_store_init(&store, &media, 0, sizeof(image));
        TEST_ASSERT_TRUE(irr_operation_store_set_policy_callback(&store, WateringLoop::policyRecord, nullptr));
        TEST_ASSERT_EQUAL_UINT32(0, irr_operation_store_recover(&store));
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_append_policy(&store, bytes, sizeof(bytes)));
    }
    CommissioningCoordinator c; DeviceSupervisor s(c); WateringCoordinator w(c, s);
    WateringLoop loop(c, s, w); commission(c, s);
    auto e = scheduled_entry(); e.schedule.minute = 3;
    TEST_ASSERT_TRUE(loop.addEntry(e));
    irr_media_t media; irr_media_init(&media, IRR_MEDIA_FRAM, image, sizeof(image), 1);
    irr_operation_store_t store; irr_operation_store_init(&store, &media, 0, sizeof(image));
    TEST_ASSERT_TRUE(irr_operation_store_set_policy_callback(&store, WateringLoop::policyRecord, &loop));
    TEST_ASSERT_EQUAL_UINT32(0, irr_operation_store_recover(&store));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_visit_policy(&store));
    TEST_ASSERT_TRUE(w.attachOperationStore(&store));
    uint8_t expected[32], actual[32];
    irr_sha256_ctx_t hash; irr_sha256_init(&hash);
    const uint8_t domain[] = {'I','R','R','-','P','O','L','I','C','Y',1};
    const uint8_t count[] = {1, 0, 0, 0};
    irr_sha256_update(&hash, domain, sizeof(domain));
    irr_sha256_update(&hash, count, sizeof(count));
    irr_sha256_update(&hash, bytes, sizeof(bytes));
    TEST_ASSERT_TRUE(irr_sha256_final(&hash, expected));
    TEST_ASSERT_TRUE(loop.retainedPolicyDigest(actual));
    TEST_ASSERT_EQUAL_MEMORY(expected, actual, sizeof(actual)); // shipped v1 digest bytes
    int64_t occurrence;
    TEST_ASSERT_TRUE(loop.nextScheduledOccurrence(0, epoch_at(6, 6), &occurrence, nullptr));
    TEST_ASSERT_EQUAL_INT64(epoch_at(6, 3) + 86400, occurrence);
    Feedback fb; (void)loop.step(0, epoch_at(6, 6), fb, nullptr, nullptr);
    TEST_ASSERT_EQUAL_UINT32(0, loop.schedulesClaimed());
    auto codec = WateringLoop::policyValidationCodec();
    WateringLoop::PolicyValidationWorkspace ws{}; ws.count = 1; ws.entries[0] = e;
    TEST_ASSERT_TRUE(codec(&ws, bytes, sizeof(bytes), false));
    bytes[0] = 2; TEST_ASSERT_FALSE(codec(&ws, bytes, sizeof(bytes), false)); // no short v2
    TEST_ASSERT_TRUE(loop.flushCleanPolicy(1, actual)); // migration writes a bound v2
    TEST_ASSERT_EQUAL_UINT32(2, store.journal.count);
    const uint32_t offset = IRR_JOURNAL_HEADER_SIZE + 80 + IRR_JOURNAL_CRC_SIZE;
    uint64_t seq; uint8_t kind, payload[IRR_JOURNAL_MAX_PAYLOAD], length;
    TEST_ASSERT_TRUE(irr_journal_decode(image + offset, sizeof(image) - offset,
        &seq, &kind, payload, &length) != 0);
    TEST_ASSERT_EQUAL_UINT8(WateringLoop::kPolicyV2Bytes, length);
    TEST_ASSERT_EQUAL_UINT8(2, payload[0]);
    TEST_ASSERT_EQUAL_UINT8(3, payload[94]);
}

static void test_saturated_missed_counter_still_persists_closed_window_exclusion(void)
{
    uint8_t bytes[80]{}; bytes[0] = 1; bytes[1] = 5;
    fixture_policy_number(bytes + 2, 42, 8);
    fixture_policy_number(bytes + 10, UINT64_MAX, 8);
    fixture_policy_number(bytes + 18, epoch_at(5, 0), 8);
    fixture_policy_number(bytes + 26, UINT64_MAX, 8);
    fixture_policy_number(bytes + 34, UINT32_MAX, 4);
    uint8_t image[1024]; memset(image, 0xff, sizeof(image));
    irr_media_t media; irr_media_init(&media, IRR_MEDIA_FRAM, image, sizeof(image), 1);
    irr_operation_store_t store; irr_operation_store_init(&store, &media, 0, sizeof(image));
    CommissioningCoordinator c; DeviceSupervisor s(c); WateringCoordinator w(c, s);
    WateringLoop loop(c, s, w); commission(c, s);
    TEST_ASSERT_TRUE(loop.addEntry(scheduled_entry()));
    TEST_ASSERT_TRUE(WateringLoop::policyRecord(&loop, bytes, sizeof(bytes), true));
    TEST_ASSERT_TRUE(irr_operation_store_set_policy_callback(&store, WateringLoop::policyRecord, &loop));
    TEST_ASSERT_EQUAL_UINT32(0, irr_operation_store_recover(&store));
    TEST_ASSERT_TRUE(w.attachOperationStore(&store));
    uint8_t digest[32]; TEST_ASSERT_TRUE(loop.flushCleanPolicy(0, digest));
    Feedback fb; (void)loop.step(1, epoch_at(6, 30), fb, nullptr, nullptr);
    TEST_ASSERT_EQUAL_UINT32(2, store.journal.count);
    (void)loop.step(2, epoch_at(6, 10), fb, nullptr, nullptr);
    TEST_ASSERT_EQUAL_UINT32(0, loop.schedulesClaimed());
}

static void test_extra_start_live_edits_preserve_evaluated_policy(void)
{
    for (unsigned moisture = 0; moisture < 2; ++moisture) {
        CommissioningCoordinator c; DeviceSupervisor s(c); WateringCoordinator w(c, s);
        WateringLoop loop(c, s, w); commission(c, s);
        auto e = scheduled_entry();
        e.moisture_enabled = moisture != 0;
        e.moisture_sensor_serial = moisture ? 1 : 0;
        e.schedule.start_count = 4;
        for (unsigned i = 0; i < 3; ++i) e.schedule.extra_hour[i] = uint8_t(12 + i);
        TEST_ASSERT_TRUE(loop.addEntry(e));
        irr_telemetry_t sample{}; sample.value = 900; sample.quality = IRR_QUALITY_VALID;
        (void)loop.step(0, epoch_at(5, 0), Feedback{}, test_moisture_fn, &sample);
        TEST_ASSERT_FALSE(w.active());
        for (unsigned i = 0; i < 3; ++i) {
            auto edited = e;
            // Avoid a duplicate time so rejection exercises comparison, not validation.
            edited.schedule.extra_hour[i] = uint8_t(18 + i);
            TEST_ASSERT_FALSE(loop.prepareConfiguration(42, &edited, 1));
            edited = e; ++edited.schedule.extra_minute[i];
            TEST_ASSERT_FALSE(loop.prepareConfiguration(42, &edited, 1));
        }
        auto edited = e; edited.schedule.start_count = 3;
        TEST_ASSERT_FALSE(loop.prepareConfiguration(42, &edited, 1));
        TEST_ASSERT_EQUAL_UINT8(4, loop.entry(0).schedule.start_count);
        TEST_ASSERT_EQUAL_MEMORY(e.schedule.extra_hour, loop.entry(0).schedule.extra_hour, 3);
        if (moisture) {
            irr_moisture_t state{};
            TEST_ASSERT_TRUE(loop.moistureState(0, state));
            TEST_ASSERT_EQUAL_INT(IRR_MOISTURE_TARGET_REACHED, state.state);
        }
    }
}

static void test_extra_start_live_edit_before_evaluation_updates_scheduler(void)
{
    CommissioningCoordinator c; DeviceSupervisor s(c); WateringCoordinator w(c, s);
    WateringLoop loop(c, s, w); commission(c, s);
    auto e = scheduled_entry();
    TEST_ASSERT_TRUE(loop.addEntry(e));
    e.schedule.start_count = 4;
    for (unsigned i = 0; i < 3; ++i) e.schedule.extra_hour[i] = uint8_t(12 + i);
    TEST_ASSERT_TRUE(loop.prepareConfiguration(42, &e, 0));
    loop.applyPreparedConfiguration();
    int64_t occurrence = -1;
    TEST_ASSERT_TRUE(loop.nextScheduledOccurrence(0, epoch_at(11, 0), &occurrence, nullptr));
    TEST_ASSERT_EQUAL_INT64(epoch_at(12, 0), occurrence);
    (void)loop.step(0, epoch_at(12, 0), Feedback{}, nullptr, nullptr);
    TEST_ASSERT_EQUAL_UINT32(1, loop.schedulesClaimed());
    e.schedule.start_count = 5; // rejected before walking fixed-size extra-start arrays
    TEST_ASSERT_FALSE(loop.prepareConfiguration(42, &e, 1));
}

static void test_legacy_single_start_live_edit_does_not_replay_claim(void)
{
    CommissioningCoordinator c; DeviceSupervisor s(c); WateringCoordinator w(c, s);
    WateringLoop loop(c, s, w); commission(c, s);
    auto e = scheduled_entry();
    TEST_ASSERT_TRUE(loop.addEntry(e)); // legacy start_count == 0
    Harness h; h.init(); h.pc_target_ul = 5000;
    h.pc_deadline = 10000000; h.pc_permit = 3000000;
    drive_loop(loop, w, h, epoch_at(6, 0), nullptr, nullptr, 100);
    (void)w.step(100000, h.feedback(100000));
    e.schedule.start_count = 1;
    e.schedule.extra_hour[2] = 255; // inactive slots are ignored by the scheduler
    TEST_ASSERT_TRUE(loop.prepareConfiguration(42, &e, 100000));
    loop.applyPreparedConfiguration();
    (void)loop.step(100000, epoch_at(6, 5), Feedback{}, nullptr, nullptr);
    TEST_ASSERT_EQUAL_UINT32(1, loop.schedulesClaimed());
    TEST_ASSERT_FALSE(w.hasQueuedWork());
    int64_t occurrence = -1;
    TEST_ASSERT_TRUE(loop.nextScheduledOccurrence(0, epoch_at(6, 5), &occurrence, nullptr));
    TEST_ASSERT_EQUAL_INT64(epoch_at(6, 0) + 86400, occurrence);
    e.schedule.start_count = 2; e.schedule.extra_hour[0] = 12;
    TEST_ASSERT_FALSE(loop.prepareConfiguration(42, &e, 100001));
}

static void test_multistart_policy_media_binding_and_replay_exclusion(void)
{
    uint8_t image[2048]; memset(image, 0xff, sizeof(image));
    auto e = scheduled_entry(); e.schedule.start_count = 4;
    for (unsigned i = 0; i < 3; ++i) e.schedule.extra_hour[i] = uint8_t(12 + i);
    uint8_t digest[32];
    {
        CommissioningCoordinator c; DeviceSupervisor s(c); WateringCoordinator w(c, s);
        WateringLoop loop(c, s, w); commission(c, s);
        TEST_ASSERT_TRUE(loop.addEntry(e));
        Harness h; h.init(); h.pc_target_ul = 5000;
        h.pc_deadline = 10000000; h.pc_permit = 3000000;
        drive_loop(loop, w, h, epoch_at(12, 0), nullptr, nullptr, 100);
        TEST_ASSERT_EQUAL_UINT32(1, loop.schedulesClaimed());
        (void)w.step(100000, h.feedback(100000));
        irr_media_t media; irr_media_init(&media, IRR_MEDIA_FRAM, image, sizeof(image), 1);
        irr_operation_store_t store; irr_operation_store_init(&store, &media, 0, sizeof(image));
        TEST_ASSERT_TRUE(irr_operation_store_set_policy_callback(&store, WateringLoop::policyRecord, &loop));
        TEST_ASSERT_EQUAL_UINT32(0, irr_operation_store_recover(&store));
        TEST_ASSERT_TRUE(w.attachOperationStore(&store));
        TEST_ASSERT_TRUE(loop.flushCleanPolicy(100000, digest));
    }
    for (unsigned variant = 0; variant < 9; ++variant) {
        uint8_t reopened[sizeof(image)]; memcpy(reopened, image, sizeof(image));
        irr_media_t media; irr_media_init(&media, IRR_MEDIA_FRAM, reopened, sizeof(reopened), 1);
        irr_operation_store_t store; irr_operation_store_init(&store, &media, 0, sizeof(reopened));
        CommissioningCoordinator c; DeviceSupervisor s(c); WateringCoordinator w(c, s);
        WateringLoop loop(c, s, w); commission(c, s);
        auto loaded = e;
        if (variant == 1) { loaded.volume_ul = 7000; loaded.config_revision = 99; }
        if (variant == 2) loaded.schedule.start_count = 3;
        if (variant >= 3 && variant < 6) loaded.schedule.extra_hour[variant - 3] += 6;
        if (variant >= 6) ++loaded.schedule.extra_minute[variant - 6];
        TEST_ASSERT_TRUE(loop.addEntry(loaded));
        TEST_ASSERT_TRUE(irr_operation_store_set_policy_callback(&store, WateringLoop::policyRecord, &loop));
        TEST_ASSERT_EQUAL_UINT32(0, irr_operation_store_recover(&store));
        const auto status = irr_operation_store_visit_policy(&store);
        TEST_ASSERT_TRUE(w.attachOperationStore(&store));
        if (variant >= 2) {
            TEST_ASSERT_NOT_EQUAL(IRR_OPERATION_STORE_OK, status);
            TEST_ASSERT_FALSE(loop.policyReady());
        } else {
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, status);
            uint8_t actual[32]; TEST_ASSERT_TRUE(loop.retainedPolicyDigest(actual));
            TEST_ASSERT_EQUAL_MEMORY(digest, actual, sizeof(actual));
            int64_t occurrence = -1;
            TEST_ASSERT_TRUE(loop.nextScheduledOccurrence(0, epoch_at(12, 5), &occurrence, nullptr));
            TEST_ASSERT_EQUAL_INT64(epoch_at(13, 0), occurrence);
        }
        (void)loop.step(0, epoch_at(12, 5), Feedback{}, nullptr, nullptr);
        TEST_ASSERT_EQUAL_UINT32(0, loop.schedulesClaimed());
        TEST_ASSERT_FALSE(w.hasQueuedWork());
        TEST_ASSERT_EQUAL_MEMORY(image, reopened, sizeof(image));
    }
}

static void test_versioned_policy_codec_rejects_unbound_and_malformed_starts(void)
{
    uint8_t image[1024]; memset(image, 0xff, sizeof(image));
    auto e = scheduled_entry();
    uint8_t bytes[IRR_JOURNAL_MAX_PAYLOAD]{}, length;
    {
        CommissioningCoordinator c; DeviceSupervisor s(c); WateringCoordinator w(c, s);
        WateringLoop loop(c, s, w); commission(c, s);
        TEST_ASSERT_TRUE(loop.addEntry(e));
        irr_media_t media; irr_media_init(&media, IRR_MEDIA_FRAM, image, sizeof(image), 1);
        irr_operation_store_t store; irr_operation_store_init(&store, &media, 0, sizeof(image));
        TEST_ASSERT_TRUE(irr_operation_store_set_policy_callback(&store, WateringLoop::policyRecord, &loop));
        TEST_ASSERT_EQUAL_UINT32(0, irr_operation_store_recover(&store));
        TEST_ASSERT_TRUE(w.attachOperationStore(&store));
        (void)loop.step(0, epoch_at(5, 0), Feedback{}, nullptr, nullptr);
        uint64_t seq; uint8_t kind;
        TEST_ASSERT_TRUE(irr_journal_decode(image, sizeof(image), &seq, &kind, bytes, &length) != 0);
    }
    auto codec = WateringLoop::policyValidationCodec();
    WateringLoop::PolicyValidationWorkspace ws{}; ws.count = 1; ws.entries[0] = e;
    TEST_ASSERT_EQUAL_UINT8(WateringLoop::kPolicyV2Bytes, length);
    bytes[0] = 3; bytes[98] = 1; length = WateringLoop::kPolicyV3Bytes;
    TEST_ASSERT_FALSE(codec(&ws, bytes, WateringLoop::kPolicyV2Bytes, false));
    TEST_ASSERT_FALSE(codec(&ws, bytes, uint8_t(length - 1), false));
    bytes[97] = 1;
    TEST_ASSERT_FALSE(codec(&ws, bytes, length, false));
    bytes[97] = 0;
    TEST_ASSERT_EQUAL_UINT8(1, bytes[98]);
    TEST_ASSERT_TRUE(codec(&ws, bytes, length, false));
    ws.entries[0].schedule.start_count = 1;
    ws.entries[0].schedule.extra_hour[2] = 255; // normalized inactive slots
    TEST_ASSERT_TRUE(codec(&ws, bytes, length, false));
    for (unsigned field = 0; field < 7; ++field) {
        uint8_t malformed[WateringLoop::kPolicyV3Bytes]; memcpy(malformed, bytes, length);
        malformed[98 + field] = 255;
        TEST_ASSERT_FALSE(codec(&ws, malformed, length, false));
    }
    bytes[98] = 2; bytes[99] = 6; // duplicate first start
    TEST_ASSERT_FALSE(codec(&ws, bytes, length, false));
    bytes[99] = 12;
    TEST_ASSERT_TRUE(WateringLoop::policyRecord(nullptr, bytes, length, false));
    TEST_ASSERT_FALSE(codec(&ws, bytes, length, false)); // count mismatch with evidence
    bytes[98] = 1; bytes[99] = 0;
    for (unsigned version = 1; version <= 2; ++version) {
        bytes[0] = uint8_t(version);
        const uint8_t size = version == 1 ? WateringLoop::kPolicyV1Bytes : WateringLoop::kPolicyV2Bytes;
        TEST_ASSERT_TRUE(codec(&ws, bytes, size, false)); // shipped single-start evidence
        ws.entries[0].schedule.start_count = 2;
        ws.entries[0].schedule.extra_hour[0] = 12;
        TEST_ASSERT_FALSE(codec(&ws, bytes, size, false));
        CommissioningCoordinator c; DeviceSupervisor s(c); WateringCoordinator w(c, s);
        WateringLoop loop(c, s, w); commission(c, s);
        TEST_ASSERT_TRUE(loop.addEntry(ws.entries[0]));
        TEST_ASSERT_FALSE(WateringLoop::policyRecord(&loop, bytes, size, true));
        TEST_ASSERT_FALSE(loop.policyReady());
        (void)loop.step(0, epoch_at(12, 0), Feedback{}, nullptr, nullptr);
        TEST_ASSERT_EQUAL_UINT32(0, loop.schedulesClaimed());
        ws.entries[0] = e;
    }
}

static void test_multistart_claim_only_crash_and_full_media_fail_closed(void)
{
    for (unsigned full = 0; full < 2; ++full) {
        uint8_t image[2048]; memset(image, 0xff, sizeof(image));
        const uint32_t capacity = full ?
            IRR_JOURNAL_HEADER_SIZE + WateringLoop::kPolicyV3Bytes + IRR_JOURNAL_CRC_SIZE : sizeof(image);
        auto e = scheduled_entry(); e.schedule.start_count = 2; e.schedule.extra_hour[0] = 12;
        {
            CommissioningCoordinator c; DeviceSupervisor s(c); WateringCoordinator w(c, s);
            WateringLoop loop(c, s, w); commission(c, s);
            TEST_ASSERT_TRUE(loop.addEntry(e));
            irr_media_t media; irr_media_init(&media, IRR_MEDIA_FRAM, image, sizeof(image), 1);
            irr_operation_store_t store; irr_operation_store_init(&store, &media, 0, capacity);
            TEST_ASSERT_TRUE(irr_operation_store_set_policy_callback(&store, WateringLoop::policyRecord, &loop));
            TEST_ASSERT_EQUAL_UINT32(0, irr_operation_store_recover(&store));
            TEST_ASSERT_TRUE(w.attachOperationStore(&store));
            (void)loop.step(0, epoch_at(12, 0), Feedback{}, nullptr, nullptr);
            TEST_ASSERT_EQUAL_UINT32(full ? 0 : 1, loop.schedulesClaimed());
            if (full) {
                TEST_ASSERT_FALSE(loop.policyReady());
                TEST_ASSERT_FALSE(w.hasQueuedWork());
                TEST_ASSERT_FALSE(w.active());
                for (unsigned i = capacity; i < sizeof(image); ++i) TEST_ASSERT_EQUAL_UINT8(255, image[i]);
            } else {
                // Crash after the durable claim but before OP_ADMIT or dispatch intent.
                const uint32_t claim_end = 2 * (IRR_JOURNAL_HEADER_SIZE +
                    WateringLoop::kPolicyV3Bytes + IRR_JOURNAL_CRC_SIZE);
                memset(image + claim_end, 0xff, sizeof(image) - claim_end);
            }
        }
        if (full) continue;
        CommissioningCoordinator c; DeviceSupervisor s(c); WateringCoordinator w(c, s);
        WateringLoop loop(c, s, w); commission(c, s);
        TEST_ASSERT_TRUE(loop.addEntry(e));
        irr_media_t media; irr_media_init(&media, IRR_MEDIA_FRAM, image, sizeof(image), 1);
        irr_operation_store_t store; irr_operation_store_init(&store, &media, 0, sizeof(image));
        TEST_ASSERT_TRUE(irr_operation_store_set_policy_callback(&store, WateringLoop::policyRecord, &loop));
        TEST_ASSERT_EQUAL_UINT32(0, irr_operation_store_recover(&store));
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_visit_policy(&store));
        TEST_ASSERT_TRUE(w.attachOperationStore(&store));
        (void)loop.step(0, epoch_at(12, 5), Feedback{}, nullptr, nullptr);
        TEST_ASSERT_EQUAL_UINT32(0, loop.schedulesClaimed());
        TEST_ASSERT_FALSE(w.hasQueuedWork());
        int64_t occurrence = -1;
        TEST_ASSERT_TRUE(loop.nextScheduledOccurrence(0, epoch_at(12, 5), &occurrence, nullptr));
        TEST_ASSERT_EQUAL_INT64(epoch_at(6, 0) + 86400, occurrence);
    }
}

static void test_campaign_start_epoch_persists_across_reboot(void)
{
    uint8_t image[8192]; memset(image, 0xff, sizeof(image));
    const auto entry = [] {
        auto e = moisture_entry_with_window();
        e.zone_id = 42;
        e.schedule_enabled = false;
        e.moisture.campaign_max_elapsed_s = 3600;
        return e;
    }();
    const int64_t expected_start = epoch_at(6, 0);
    uint8_t digest[32];
    irr_moisture_t before{};
    {
        CommissioningCoordinator c; DeviceSupervisor s(c); WateringCoordinator w(c, s);
        WateringLoop loop(c, s, w); commission(c, s);
        TEST_ASSERT_TRUE(loop.addEntry(entry));
        Harness h; h.init();
        h.pc_target_ul = 5000; h.pc_deadline = 10000000; h.pc_permit = 3000000;
        irr_telemetry_t sample{}; sample.value = 100; sample.quality = IRR_QUALITY_VALID;
        drive_loop(loop, w, h, expected_start, test_moisture_fn, &sample, 100);
        loop.trackPending(100000);
        TEST_ASSERT_FALSE(loop.pendingPolicy());
        TEST_ASSERT_TRUE(loop.moistureState(0, before));
        TEST_ASSERT_EQUAL_UINT32(1, before.campaign_doses);
        TEST_ASSERT_EQUAL_INT64(expected_start, before.campaign_start_epoch_s);
        (void)w.step(100000, h.feedback(100000));
        irr_media_t media; irr_media_init(&media, IRR_MEDIA_FRAM, image, sizeof(image), 1);
        irr_operation_store_t store; irr_operation_store_init(&store, &media, 0, sizeof(image));
        TEST_ASSERT_TRUE(irr_operation_store_set_policy_callback(&store,
            WateringLoop::policyRecord, &loop));
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_recover(&store));
        TEST_ASSERT_TRUE(w.attachOperationStore(&store));
        TEST_ASSERT_TRUE(loop.flushCleanPolicy(100000, digest));
        uint64_t seq; uint8_t kind, payload[IRR_JOURNAL_MAX_PAYLOAD], length;
        TEST_ASSERT_TRUE(irr_journal_decode(image, sizeof(image), &seq, &kind,
            payload, &length) != 0);
        TEST_ASSERT_EQUAL_UINT8(4, payload[0]);
        TEST_ASSERT_EQUAL_UINT8(WateringLoop::kPolicyV4Bytes, length);
        uint64_t raw_start = 0;
        for (unsigned i = 0; i < 8; ++i)
            raw_start |= static_cast<uint64_t>(payload[105 + i]) << (8 * i);
        TEST_ASSERT_EQUAL_INT64(expected_start, static_cast<int64_t>(raw_start));
    }
    uint8_t restored[sizeof(image)]; memcpy(restored, image, sizeof(image));
    irr_media_t media; irr_media_init(&media, IRR_MEDIA_FRAM, restored, sizeof(restored), 1);
    irr_operation_store_t store; irr_operation_store_init(&store, &media, 0, sizeof(restored));
    CommissioningCoordinator c; DeviceSupervisor s(c); WateringCoordinator w(c, s);
    WateringLoop loop(c, s, w); commission(c, s);
    TEST_ASSERT_TRUE(loop.addEntry(entry));
    TEST_ASSERT_TRUE(irr_operation_store_set_policy_callback(&store,
        WateringLoop::policyRecord, &loop));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_recover(&store));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_visit_policy(&store));
    w.attachOperationStore(&store);
    irr_moisture_t after{};
    TEST_ASSERT_TRUE(loop.moistureState(0, after));
    TEST_ASSERT_EQUAL_INT64(expected_start, after.campaign_start_epoch_s);
    TEST_ASSERT_EQUAL_UINT32(before.campaign_doses, after.campaign_doses);
    TEST_ASSERT_EQUAL_UINT64(before.campaign_ul, after.campaign_ul);
    TEST_ASSERT_EQUAL_INT(before.state, after.state);
}

static void test_v4_start_validation_and_v3_migration(void)
{
    auto entry = moisture_entry_with_window();
    entry.zone_id = 42;
    entry.schedule_enabled = false;
    entry.moisture.campaign_max_elapsed_s = 3600;
    uint8_t v4[WateringLoop::kPolicyV4Bytes]{};
    v4[0] = 4; v4[1] = 2; /* moisture only, not yet evaluated */
    fixture_policy_number(v4 + 2, 42, 8);
    fixture_policy_number(v4 + 38, 5000, 8);
    fixture_policy_number(v4 + 46, 1, 4);
    fixture_policy_number(v4 + 50, 5000, 8);
    fixture_policy_number(v4 + 58, 1, 4);
    v4[62] = IRR_MOISTURE_AWAITING_SOAK;
    fixture_policy_number(v4 + 63, INT64_C(1800000000), 8);
    fixture_policy_number(v4 + 105, 1234, 8);
    {
        CommissioningCoordinator c; DeviceSupervisor s(c); WateringCoordinator w(c, s);
        WateringLoop loop(c, s, w); commission(c, s);
        TEST_ASSERT_TRUE(loop.addEntry(entry));
        TEST_ASSERT_TRUE(WateringLoop::policyRecord(&loop, v4, sizeof(v4), true));
        irr_moisture_t state{};
        TEST_ASSERT_TRUE(loop.moistureState(0, state));
        TEST_ASSERT_EQUAL_INT64(1234, state.campaign_start_epoch_s);
    }
    /* A shipped v3 payload has no start field and restores as 0. */
    uint8_t v3[WateringLoop::kPolicyV3Bytes];
    memcpy(v3, v4, sizeof(v3));
    v3[0] = 3;
    {
        CommissioningCoordinator c; DeviceSupervisor s(c); WateringCoordinator w(c, s);
        WateringLoop loop(c, s, w); commission(c, s);
        TEST_ASSERT_TRUE(loop.addEntry(entry));
        TEST_ASSERT_TRUE(WateringLoop::policyRecord(&loop, v3, sizeof(v3), true));
        irr_moisture_t state{};
        TEST_ASSERT_TRUE(loop.moistureState(0, state));
        TEST_ASSERT_EQUAL_INT64(0, state.campaign_start_epoch_s);
        TEST_ASSERT_EQUAL_UINT32(1, state.campaign_doses);
    }
    /* A start epoch cannot exist without campaign counters. */
    uint8_t bad[sizeof(v4)]; memcpy(bad, v4, sizeof(v4));
    fixture_policy_number(bad + 38, 0, 8);
    fixture_policy_number(bad + 46, 0, 4);
    fixture_policy_number(bad + 50, 0, 8);
    fixture_policy_number(bad + 58, 0, 4);
    bad[62] = IRR_MOISTURE_IDLE;
    TEST_ASSERT_FALSE(WateringLoop::policyRecord(nullptr, bad, sizeof(bad), false));
    /* Malformed/out-of-range start epochs are rejected, not reinterpreted. */
    fixture_policy_number(bad + 38, 5000, 8);
    fixture_policy_number(bad + 46, 1, 4);
    fixture_policy_number(bad + 50, 5000, 8);
    fixture_policy_number(bad + 58, 1, 4);
    bad[62] = IRR_MOISTURE_AWAITING_SOAK;
    fixture_policy_number(bad + 105, UINT64_MAX, 8);
    TEST_ASSERT_FALSE(WateringLoop::policyRecord(nullptr, bad, sizeof(bad), false));
    fixture_policy_number(bad + 105, static_cast<uint64_t>(INT64_MAX), 8);
    TEST_ASSERT_FALSE(WateringLoop::policyRecord(nullptr, bad, sizeof(bad), false));
    /* A zero start with live counters is the legacy/no-cap shape and is valid. */
    fixture_policy_number(bad + 105, 0, 8);
    TEST_ASSERT_TRUE(WateringLoop::policyRecord(nullptr, bad, sizeof(bad), false));
}

static void test_loop_elapsed_cap_and_missing_civil_epoch(void)
{
    for (unsigned enabled = 0; enabled < 2; ++enabled) {
        CommissioningCoordinator c; DeviceSupervisor s(c); WateringCoordinator w(c, s);
        WateringLoop loop(c, s, w); commission(c, s);
        auto e = moisture_entry_with_window();
        e.zone_id = 42;
        e.schedule_enabled = false;
        e.moisture.campaign_max_elapsed_s = enabled ? 3600u : 0u;
        TEST_ASSERT_TRUE(loop.addEntry(e));
        irr_telemetry_t sample{}; sample.value = 100; sample.quality = IRR_QUALITY_VALID;
        Feedback fb;
        (void)loop.step(0, WateringLoop::kCivilEpochUnavailable, fb,
                        test_moisture_fn, &sample);
        TEST_ASSERT_EQUAL_UINT32(enabled ? 0u : 1u, loop.dosesReleased());
        irr_moisture_t state{};
        TEST_ASSERT_TRUE(loop.moistureState(0, state));
        TEST_ASSERT_EQUAL_INT64(0, state.campaign_start_epoch_s);
        TEST_ASSERT_EQUAL_UINT32(enabled ? 0u : 1u, state.campaign_doses);
    }
}

static void test_recovered_active_campaign_age_is_unknown_in_all_policy_versions(void)
{
    const uint8_t sizes[] = {WateringLoop::kPolicyV1Bytes, WateringLoop::kPolicyV2Bytes,
                             WateringLoop::kPolicyV3Bytes, WateringLoop::kPolicyV4Bytes};
    for (unsigned version = 1; version <= 4; ++version) {
        uint8_t bytes[WateringLoop::kPolicyV4Bytes]{};
        bytes[0] = uint8_t(version); bytes[1] = 2;
        fixture_policy_number(bytes + 2, 42, 8);
        std::memset(bytes + 10, 0xff, 24);
        fixture_policy_number(bytes + 38, 5000, 8);
        fixture_policy_number(bytes + 46, 1, 4);
        fixture_policy_number(bytes + 50, 5000, 8);
        fixture_policy_number(bytes + 58, 1, 4);
        if (version == 4) fixture_policy_number(bytes + 105, epoch_at(6, 0), 8);
        CommissioningCoordinator c; DeviceSupervisor s(c); WateringCoordinator w(c, s);
        WateringLoop loop(c, s, w); commission(c, s);
        auto e = moisture_entry_with_window(); e.zone_id = 42; e.schedule_enabled = false;
        e.moisture.soak_minutes = 0; e.moisture.campaign_max_elapsed_s = 3600;
        TEST_ASSERT_TRUE(loop.addEntry(e));
        TEST_ASSERT_TRUE(WateringLoop::policyRecord(&loop, bytes, sizes[version - 1], true));
        irr_moisture_t state{};
        TEST_ASSERT_TRUE(loop.moistureState(0, state));
        TEST_ASSERT_FALSE(state.campaign_age_known);
        TEST_ASSERT_EQUAL_INT64(version == 4 ? epoch_at(6, 0) : 0, state.campaign_start_epoch_s);
        irr_telemetry_t sample{}; sample.value = 100; sample.quality = IRR_QUALITY_VALID;
        (void)loop.step(0, epoch_at(6, 0) + 1, Feedback{}, test_moisture_fn, &sample);
        TEST_ASSERT_TRUE(loop.moistureState(0, state));
        TEST_ASSERT_EQUAL(IRR_MOISTURE_LIMIT_REACHED, state.state);
        TEST_ASSERT_EQUAL_UINT32(1, state.campaign_doses);
        TEST_ASSERT_EQUAL_UINT32(0, loop.dosesReleased());
        TEST_ASSERT_FALSE(w.active());
        TEST_ASSERT_FALSE(w.hasQueuedWork());
    }
}

static void test_elapsed_limit_write_failure_fences_admission(void)
{
    uint8_t image[4096]; std::memset(image, 0xff, sizeof(image));
    irr_media_t media; irr_media_init(&media, IRR_MEDIA_FRAM, image, sizeof(image), 1);
    irr_operation_store_t store; irr_operation_store_init(&store, &media, 0, sizeof(image));
    CommissioningCoordinator c; DeviceSupervisor s(c); WateringCoordinator w(c, s);
    WateringLoop loop(c, s, w); commission(c, s);
    auto e = moisture_entry_with_window(); e.zone_id = 42; e.schedule_enabled = false;
    e.moisture.soak_minutes = 0; e.moisture.campaign_max_elapsed_s = 3600;
    TEST_ASSERT_TRUE(loop.addEntry(e));
    uint8_t bytes[WateringLoop::kPolicyV4Bytes]{};
    bytes[0] = 4; bytes[1] = 2;
    fixture_policy_number(bytes + 2, 42, 8);
    std::memset(bytes + 10, 0xff, 24);
    fixture_policy_number(bytes + 38, 5000, 8); fixture_policy_number(bytes + 46, 1, 4);
    fixture_policy_number(bytes + 50, 5000, 8); fixture_policy_number(bytes + 58, 1, 4);
    fixture_policy_number(bytes + 105, epoch_at(6, 0), 8);
    TEST_ASSERT_TRUE(WateringLoop::policyRecord(&loop, bytes, sizeof(bytes), true));
    TEST_ASSERT_TRUE(irr_operation_store_set_policy_callback(&store, WateringLoop::policyRecord, &loop));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_recover(&store));
    TEST_ASSERT_TRUE(w.attachOperationStore(&store));
    media.fault.fail_sync = true;
    irr_telemetry_t sample{}; sample.value = 100; sample.quality = IRR_QUALITY_VALID;
    (void)loop.step(0, epoch_at(6, 0) + 1, Feedback{}, test_moisture_fn, &sample);
    TEST_ASSERT_FALSE(loop.policyReady());
    TEST_ASSERT_FALSE(store.ready);
    TEST_ASSERT_EQUAL_UINT32(0, loop.dosesReleased());
    TEST_ASSERT_FALSE(w.active());
    TEST_ASSERT_FALSE(w.hasQueuedWork());
    media.fault.fail_sync = false;
    (void)loop.step(1, epoch_at(6, 0) + 2, Feedback{}, test_moisture_fn, &sample);
    TEST_ASSERT_EQUAL_UINT32(0, loop.dosesReleased());
    TEST_ASSERT_FALSE(w.hasQueuedWork());
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_recovered_active_campaign_age_is_unknown_in_all_policy_versions);
    RUN_TEST(test_elapsed_limit_write_failure_fences_admission);
    RUN_TEST(test_loop_elapsed_cap_and_missing_civil_epoch);
    RUN_TEST(test_campaign_start_epoch_persists_across_reboot);
    RUN_TEST(test_v4_start_validation_and_v3_migration);
    RUN_TEST(test_multistart_policy_media_binding_and_replay_exclusion);
    RUN_TEST(test_versioned_policy_codec_rejects_unbound_and_malformed_starts);
    RUN_TEST(test_multistart_claim_only_crash_and_full_media_fail_closed);
    RUN_TEST(test_extra_start_live_edits_preserve_evaluated_policy);
    RUN_TEST(test_extra_start_live_edit_before_evaluation_updates_scheduler);
    RUN_TEST(test_legacy_single_start_live_edit_does_not_replay_claim);
    RUN_TEST(test_schedule_cold_reconstruction_and_claim_only_crash);
    RUN_TEST(test_schedule_semantics_reject_incompatible_restore);
    RUN_TEST(test_schedule_scan_writes_only_exclusion_barriers);
    RUN_TEST(test_schedule_invalid_clocks_and_forged_admission_cannot_claim);
    RUN_TEST(test_schedule_full_and_corrupt_journal_never_dispatch);
    RUN_TEST(test_legacy_schedule_policy_imports_opaque_exclusion_barriers);
    RUN_TEST(test_saturated_missed_counter_still_persists_closed_window_exclusion);
    RUN_TEST(test_clean_policy_flush_restores_caps_and_soak_from_media_bytes);
    RUN_TEST(test_clean_policy_digest_binds_count_and_semantics_not_insertion_order);
    RUN_TEST(test_clean_policy_flush_refuses_pending_moisture_and_faults_fence_policy);
    RUN_TEST(test_offline_policy_codec_is_configuration_aware_and_read_only);
    RUN_TEST(test_offline_policy_codec_validates_moisture_restoration);
    RUN_TEST(test_pure_configuration_projection_uses_explicit_registry);
    RUN_TEST(test_prepared_dose_edit_preserves_claim_and_unrelated_entry);
    RUN_TEST(test_prepared_moisture_edit_retains_soak_budget_and_suspension);
    RUN_TEST(test_prepared_moisture_edit_does_not_clear_target_latch);
    RUN_TEST(test_prepared_volume_ceiling_blocks_actual_request);
    RUN_TEST(test_schedule_drives_delivery);
    RUN_TEST(test_schedule_claims_once);
    RUN_TEST(test_moisture_drives_delivery);
    RUN_TEST(test_per_zone_moisture_isolation);
    RUN_TEST(test_manual_delivery);
    RUN_TEST(test_moisture_recurrence_only_gates_eligibility);
    RUN_TEST(test_civil_jump_does_not_complete_moisture_soak);
    RUN_TEST(test_pending_delivery_cannot_age_out_of_soak);
    RUN_TEST(test_soak_starts_after_observed_completion);
    RUN_TEST(test_invalid_moisture_config_never_falls_back_to_schedule);
    RUN_TEST(test_unrelated_done_cannot_release_cancelled_pending_dose);
    RUN_TEST(test_invalid_completion_time_does_not_release_pending);
    RUN_TEST(test_moisture_uses_whole_multi_day_recurrence_window);
    RUN_TEST(test_policy_window_close_is_preserved_in_durable_admission);
    RUN_TEST(test_queued_schedule_revalidates_civil_and_monotonic_windows);
    RUN_TEST(test_schedule_preview_tracks_the_execution_claim_without_mutation);
    RUN_TEST(test_schedule_preview_pending_scan_is_read_only_and_resumes_on_tick);
    RUN_TEST(test_invalid_selected_recurrence_is_not_installed);
    RUN_TEST(test_infeasible_window_does_not_claim_or_consume_moisture_dose);
    RUN_TEST(test_sensor_binding_is_explicit_and_independent_of_delivery_vc);
    RUN_TEST(test_old_sensor_acquisition_is_not_refreshed_by_lookup);
    RUN_TEST(test_policy_edits_rearm_and_suspension_preserve_work);
    RUN_TEST(test_soak_edit_after_completion_cannot_release_early);
    RUN_TEST(test_terminal_observation_survives_an_invalid_time_step);
    return UNITY_END();
}
