// Requirements: COM-T-007, SIM-T-007
#include <cstdio>
#include <cstring>
#include <vector>

#include "unity.h"

#include "sim/world/topology.h"
#include "controllers/wc/api/wc_api.h"
/* Fault the actual reply bytes without adding production test hooks. */
#define private public
#include "sim/world/rs485_network.h"
#undef private

using namespace irr;

extern "C" void setUp(void) {}
extern "C" void tearDown(void) {}

static void test_discovery_snapshot(void)
{
    Rs485Network net;
    SimTopology t = makeDefaultTopology();
    net.resync(t);

    irr_wc_topology_t out;
    TEST_ASSERT_TRUE(net.snapshot(&out));
    TEST_ASSERT_TRUE(out.configured);
    TEST_ASSERT_EQUAL_UINT8(4, out.line_count);

    /* Default fixture: one PC + four VCs. */
    TEST_ASSERT_EQUAL_UINT8(1, out.pc_count);
    TEST_ASSERT_EQUAL_UINT8(1, out.pcs[0].id);
    TEST_ASSERT_EQUAL_STRING("PC-0001", out.pcs[0].serial);
    TEST_ASSERT_TRUE(out.pcs[0].online);
    TEST_ASSERT_TRUE(out.pcs[0].address != 0);

    /* line 1: VC-0001, VC-0002; line 2: VC-0003; line 3: VC-0004; line 4: empty */
    TEST_ASSERT_EQUAL_UINT8(1, out.lines[0].id);
    TEST_ASSERT_EQUAL_UINT8(2, out.lines[0].vc_count);
    TEST_ASSERT_EQUAL_UINT8(1, out.lines[0].vcs[0].id);
    TEST_ASSERT_EQUAL_STRING("VC-0001", out.lines[0].vcs[0].serial);
    TEST_ASSERT_TRUE(out.lines[0].vcs[0].online);
    TEST_ASSERT_EQUAL_STRING("VC-0002", out.lines[0].vcs[1].serial);
    TEST_ASSERT_TRUE(out.lines[0].vcs[1].online);

    TEST_ASSERT_EQUAL_UINT8(1, out.lines[1].vc_count);
    TEST_ASSERT_EQUAL_STRING("VC-0003", out.lines[1].vcs[0].serial);
    TEST_ASSERT_EQUAL_UINT8(1, out.lines[2].vc_count);
    TEST_ASSERT_EQUAL_STRING("VC-0004", out.lines[2].vcs[0].serial);
    TEST_ASSERT_EQUAL_UINT8(0, out.lines[3].vc_count);

    /* Flat /network list carries all four VCs. */
    TEST_ASSERT_EQUAL_UINT8(4, out.net_vc_count);

    /* Supported sensors are projected; the fixed VC has no pressure sensor. */
    TEST_ASSERT_EQUAL_INT64(22000, out.net_vcs[0].temp_mc);
    TEST_ASSERT_EQUAL_INT64(30, out.net_vcs[0].moisture_pct);
    TEST_ASSERT_TRUE(out.net_vcs[0].temp_valid);
    TEST_ASSERT_TRUE(out.net_vcs[0].moisture_valid);
    TEST_ASSERT_FALSE(out.net_vcs[0].pressure_valid);
    TEST_ASSERT_FALSE(out.net_vcs[0].fault_pressure_sensor);
}

static void test_multi_pc_discovery(void)
{
    Rs485Network net;
    SimTopology t = makeDefaultTopology();

    /* Add a second PC with one VC on its own line 1 (serial VC-0005). */
    PcState pc2{};
    pc2.id = 2;
    std::snprintf(pc2.serial, sizeof(pc2.serial), "PC-0002");
    pc2.address = 3;
    LineState line{};
    line.id = 1;
    VcState vc{};
    vc.id = 1;
    std::snprintf(vc.serial, sizeof(vc.serial), "VC-0005");
    line.vcs.push_back(vc);
    pc2.lines.push_back(line);
    t.pcs.push_back(pc2);

    net.resync(t);

    irr_wc_topology_t out;
    TEST_ASSERT_TRUE(net.snapshot(&out));
    TEST_ASSERT_TRUE(out.configured);
    TEST_ASSERT_EQUAL_UINT8(2, out.pc_count);

    TEST_ASSERT_EQUAL_UINT8(1, out.pcs[0].id);
    TEST_ASSERT_EQUAL_STRING("PC-0001", out.pcs[0].serial);
    TEST_ASSERT_TRUE(out.pcs[0].online);
    TEST_ASSERT_EQUAL_UINT8(2, out.pcs[1].id);
    TEST_ASSERT_EQUAL_STRING("PC-0002", out.pcs[1].serial);
    TEST_ASSERT_TRUE(out.pcs[1].online);
    TEST_ASSERT_TRUE(out.pcs[1].address != 0);

    /* All five VCs discovered across both PCs. */
    TEST_ASSERT_EQUAL_UINT8(5, out.net_vc_count);
    bool found_pc2_vc = false;
    for (uint8_t i = 0; i < out.net_vc_count; i++) {
        if (out.net_vcs[i].pc_id == 2) {
            found_pc2_vc = true;
            TEST_ASSERT_EQUAL_STRING("VC-0005", out.net_vcs[i].serial);
            TEST_ASSERT_TRUE(out.net_vcs[i].online);
        }
    }
    TEST_ASSERT_TRUE(found_pc2_vc);
}

static void test_pc_fault_rs485_offline(void)
{
    Rs485Network net;
    SimTopology t = makeDefaultTopology();
    t.pcs[0].fault_rs485 = true;
    net.resync(t);

    irr_wc_topology_t out;
    TEST_ASSERT_TRUE(net.snapshot(&out));
    TEST_ASSERT_EQUAL_UINT8(1, out.pc_count);
    TEST_ASSERT_EQUAL_UINT8(1, out.pcs[0].id);
    TEST_ASSERT_FALSE(out.pcs[0].online); /* discovered but faulted */

    /* VCs remain independently reachable on the bus. */
    TEST_ASSERT_EQUAL_UINT8(4, out.net_vc_count);
    TEST_ASSERT_TRUE(out.net_vcs[0].online);
}

static void test_command_over_bus(void)
{
    Rs485Network net;
    SimTopology t = makeDefaultTopology();
    net.resync(t);
    net.step(t, 0);

    /* WC commands VC-0001 (serial 1) OPEN, then CLOSE, over the bus. */
    TEST_ASSERT_TRUE(net.applyOpen(1, 1000));
    irr_wc_topology_t out;
    TEST_ASSERT_TRUE(net.snapshot(&out));
    TEST_ASSERT_TRUE(out.lines[0].vcs[0].open);

    TEST_ASSERT_TRUE(net.applyClose(1, 2000));
    TEST_ASSERT_TRUE(net.snapshot(&out));
    TEST_ASSERT_FALSE(out.lines[0].vcs[0].open);

    /* Unknown serial is rejected. */
    TEST_ASSERT_FALSE(net.applyOpen(0xFFFFFFFFu, 3000));
}

static void test_empty_network(void)
{
    Rs485Network net;
    SimTopology t = makeDefaultTopology();
    for (PcState &pc : t.pcs) {
        for (LineState &line : pc.lines) {
            line.vcs.clear();
        }
    }
    net.resync(t);

    irr_wc_topology_t out;
    TEST_ASSERT_TRUE(net.snapshot(&out));
    TEST_ASSERT_TRUE(out.configured);
    TEST_ASSERT_EQUAL_UINT8(4, out.line_count);
    TEST_ASSERT_EQUAL_UINT8(0, out.lines[0].vc_count);
    TEST_ASSERT_EQUAL_UINT8(0, out.lines[3].vc_count);
    TEST_ASSERT_EQUAL_UINT8(0, out.net_vc_count);
    /* The PC is still discovered. */
    TEST_ASSERT_EQUAL_UINT8(1, out.pc_count);
    TEST_ASSERT_TRUE(out.pcs[0].online);
}


static void test_pc_level_telemetry_roundtrip(void)
{
    Rs485Network net;
    SimTopology t = makeDefaultTopology();
    t.pcs[0].level_ml = 12345;
    t.pcs[0].level_valid = true;
    net.resync(t);
    net.step(t, 1000);

    int64_t level = 0;
    TEST_ASSERT_TRUE(net.readPcLevel(1u, 2000, &level));
    TEST_ASSERT_EQUAL_INT64(12345, level);

    /* A stale/invalid LEVEL is not reported as a valid reading. */
    t.pcs[0].level_valid = false;
    net.step(t, 3000);
    TEST_ASSERT_FALSE(net.readPcLevel(1u, 4000, &level));
}

static void test_pc_feedback_requires_matching_operation(void)
{
    Rs485Network net;
    SimTopology t = makeDefaultTopology();
    net.resync(t);
    net.step(t, 0);

    TEST_ASSERT_TRUE(net.applyPcStart(1u, 0u, 5000u, 60000000, 30000000,
                                      1000, 42u));
    net.step(t, 2000);

    bool terminal = true;
    bool fault = true;
    bool dose_complete = true;
    uint64_t dose_ul = 99u;
    irr_validity_t validity = IRR_VALIDITY_UNKNOWN;
    TEST_ASSERT_TRUE(net.pcFeedback(1u, 42u, &terminal, &fault, &dose_complete,
                                    &dose_ul, &validity));
    TEST_ASSERT_FALSE(terminal);
    TEST_ASSERT_FALSE(fault);
    TEST_ASSERT_FALSE(dose_complete);
    TEST_ASSERT_EQUAL_UINT64(0u, dose_ul);
    TEST_ASSERT_EQUAL_INT(IRR_VALIDITY_VALID, (int)validity);

    /* A previous or missing operation identity cannot describe this core. */
    TEST_ASSERT_FALSE(net.pcFeedback(1u, 41u, &terminal, &fault,
                                     &dose_complete, &dose_ul, &validity));
    TEST_ASSERT_FALSE(net.pcFeedback(1u, IRR_OPERATION_ID_NONE, &terminal,
                                     &fault, &dose_complete, &dose_ul,
                                     &validity));

    /* An unqualified flow path never produces a valid dose measurement. */
    t.pcs[0].fault_water_meter = true;
    net.step(t, 3000);
    TEST_ASSERT_TRUE(net.pcFeedback(1u, 42u, &terminal, &fault, &dose_complete,
                                    &dose_ul, &validity));
    TEST_ASSERT_TRUE(terminal);
    TEST_ASSERT_TRUE(fault);
    TEST_ASSERT_EQUAL_INT(IRR_VALIDITY_INVALID, (int)validity);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN, dose_ul);
}

static void test_pc_feedback_never_substitutes_private_state_for_wire_status(void)
{
    Rs485Network net;
    auto t = makeDefaultTopology();
    net.resync(t);
    net.step(t, 0);
    TEST_ASSERT_TRUE(net.applyPcStart(1, 0, 5000, 60000000, 30000000, 1000, 42));
    net.step(t, 2000);
    irr_msg_pc_status_ack_t status{};
    TEST_ASSERT_TRUE(net.readPcStatus(1, 2000, &status));
    TEST_ASSERT_EQUAL_UINT64(42, status.operation_id);
    /* Private outputs deliberately disagree with the actual core's wire reply. */
    net.pcs_[0].out.state = IRR_PC_STATE_FAULT;
    net.pcs_[0].out.fault = IRR_PC_FAULT_WET;
    bool terminal = true, fault = true;
    TEST_ASSERT_TRUE(net.pcFeedback(1, 42, &terminal, &fault, nullptr, nullptr, nullptr));
    TEST_ASSERT_FALSE(terminal);
    TEST_ASSERT_FALSE(fault);
    DriverFaults broken{};
    broken.teardrop = true;
    TEST_ASSERT_TRUE(net.setPcDriverFaults(1, broken));
    TEST_ASSERT_FALSE(net.pcFeedback(1, 42, &terminal, &fault, nullptr, nullptr, nullptr));
    TEST_ASSERT_TRUE(net.setPcDriverFaults(1, DriverFaults{}));
    TEST_ASSERT_TRUE(net.pcFeedback(1, 42, &terminal, &fault, nullptr, nullptr, nullptr));
    t.pcs[0].fault_rs485 = true;
    net.step(t, 3000);
    TEST_ASSERT_FALSE(net.pcFeedback(1, 42, &terminal, &fault, nullptr, nullptr, nullptr));
    t.pcs[0].fault_rs485 = false;
    t.wc.fault_rs485 = true;
    net.step(t, 4000);
    TEST_ASSERT_FALSE(net.readPcStatus(1, 4000, &status));
}

static void test_wire_refusals_are_not_delivery_acknowledgements(void)
{
    Rs485Network net;
    auto t = makeDefaultTopology();
    net.resync(t);
    net.step(t, 0);
    TEST_ASSERT_FALSE(net.applyOpen(1, 0, 1000000, 2000000, 1000));
    TEST_ASSERT_TRUE(net.applyOpen(1, 42, 1000000, 2000000, 2000));
    TEST_ASSERT_FALSE(net.applyOpen(1, 43, 1000000, 2000000, 3000));
    TEST_ASSERT_FALSE(net.applyClose(1, 41, 4000));
    TEST_ASSERT_FALSE(net.applyRenew(1, 42, 0, 1000, 5000));
    irr_msg_status_ack_t status{};
    TEST_ASSERT_TRUE(net.readVcStatus(1, 6000, &status));
    TEST_ASSERT_EQUAL_UINT64(42, status.operation_id);
    TEST_ASSERT_TRUE(status.open);
    TEST_ASSERT_TRUE(status.lease_active);
    TEST_ASSERT_EQUAL_INT(IRR_VALIDITY_UNKNOWN, status.position_validity);
    TEST_ASSERT_FALSE(net.vcs_[0].in.feedback_supported);
    TEST_ASSERT_FALSE(net.vcs_[0].in.open_feedback);
    TEST_ASSERT_FALSE(net.vcs_[0].in.closed_feedback);
    TEST_ASSERT_EQUAL_INT(IRR_QUALITY_UNSUPPORTED, net.vcs_[0].in.coil_current_ma.quality);

    TEST_ASSERT_FALSE(net.applyPcRenew(1, 42, 1, 1000, 7000));
    TEST_ASSERT_TRUE(net.applyPcStart(1, 0, 5000, 60000000, 30000000, 8000, 42));
    TEST_ASSERT_FALSE(net.applyPcStart(1, 0, 5000, 60000000, 30000000, 9000, 43));
    TEST_ASSERT_FALSE(net.applyPcStop(1, 41, 10000));
    net.step(t, 11000);
    irr_wc_topology_t snapshot{};
    TEST_ASSERT_TRUE(net.snapshot(&snapshot));
    /* A matched, well-formed NACK is fresh communication, never acceptance. */
    TEST_ASSERT_EQUAL_INT64(1000, snapshot.last_valid_response_age_us);
}

struct ReplyMutation {
    irr_byte_link_t original{};
    unsigned field = 0;
};

static size_t mutate_reply(void *ctx, const uint8_t *data, size_t size)
{
    auto &mutation = *static_cast<ReplyMutation *>(ctx);
    irr_link_frame_t frame{};
    if (irr_link_frame_unpack(data, size, &frame) != IRR_LINK_OK) return 0;
    switch (mutation.field) {
    case 0: ++frame.src; break;
    case 1: frame.dst = IRR_LINK_ADDR_BROADCAST; break;
    case 2: ++frame.session; break;
    case 3: ++frame.seq; break;
    default: {
        irr_msg_t reply{};
        if (irr_msg_unpack(frame.payload, frame.payload_len, &reply) != IRR_CODEC_OK)
            return 0;
        if (mutation.field == 4) reply.u.command_result.command = IRR_MSG_CLOSE;
        else ++reply.u.command_result.operation_id;
        size_t payload_size = 0;
        if (irr_msg_pack(&reply, frame.payload, sizeof(frame.payload), &payload_size) != IRR_CODEC_OK)
            return 0;
        frame.payload_len = (uint8_t)payload_size;
        break;
    }
    }
    uint8_t bytes[IRR_LINK_FRAME_MAX];
    size_t length = 0;
    if (irr_link_frame_pack(&frame, bytes, sizeof(bytes), &length) != IRR_LINK_OK)
        return 0;
    return mutation.original.tx(mutation.original.ctx, bytes, length) == length ? size : 0;
}

static size_t mutation_available(void *ctx)
{
    auto &m = *static_cast<ReplyMutation *>(ctx);
    return m.original.rx_available(m.original.ctx);
}

static size_t mutation_read(void *ctx, uint8_t *bytes, size_t length)
{
    auto &m = *static_cast<ReplyMutation *>(ctx);
    return m.original.rx_read(m.original.ctx, bytes, length);
}

static bool mutation_idle(void *ctx)
{
    auto &m = *static_cast<ReplyMutation *>(ctx);
    return m.original.idle(m.original.ctx);
}

static void test_command_ack_requires_every_tuple_field(void)
{
    for (unsigned field = 0; field < 6; ++field) {
        Rs485Network net;
        auto t = makeDefaultTopology();
        net.resync(t);
        auto &vc = net.vcs_[0];
        ReplyMutation mutation{vc.link, field};
        vc.link = {&mutation, mutate_reply, mutation_available, mutation_read, mutation_idle};
        TEST_ASSERT_FALSE(net.applyOpen(1, 42, 1000000, 2000000, 1000));
        TEST_ASSERT_EQUAL_UINT64(42, vc.core.operation_id);
        TEST_ASSERT_EQUAL_INT64(1001000, vc.core.lease_expiry_us);
        TEST_ASSERT_TRUE(vc.out.valve_open); /* Actuated, but no accepted ACK. */
        TEST_ASSERT_EQUAL_INT64(-1, net.last_valid_response_age_us_);
        vc.link = mutation.original;
        TEST_ASSERT_TRUE(net.applyOpen(1, 42, 1000000, 2000000, 2000));
        TEST_ASSERT_EQUAL_INT64(1001000, vc.core.lease_expiry_us);
        TEST_ASSERT_EQUAL_UINT32(0, vc.core.cycles_this_boot);
        TEST_ASSERT_EQUAL_UINT32(2, vc.node.tx_frames);
    }
}

static void test_wire_lease_expiry_and_replay_fence(void)
{
    Rs485Network net;
    auto t = makeDefaultTopology();
    net.resync(t);
    TEST_ASSERT_TRUE(net.applyOpen(1, 42, 1000000, 2000000, 1000));
    TEST_ASSERT_TRUE(net.applyRenew(1, 42, 1, 1000, 500000));
    TEST_ASSERT_TRUE(net.applyRenew(1, 42, 1, 1000, 600000));
    TEST_ASSERT_EQUAL_INT64(1500000, net.vcs_[0].core.lease_expiry_us);
    TEST_ASSERT_FALSE(net.applyRenew(1, 42, 1, 1100, 700000));
    net.step(t, 1500000);
    TEST_ASSERT_FALSE(net.applyOpen(1, 42, 1000000, 2000000, 1500001));
    TEST_ASSERT_FALSE(net.applyRenew(1, 42, 2, 1000, 1500002));
    TEST_ASSERT_FALSE(net.vcs_[0].out.valve_open);
    TEST_ASSERT_TRUE(net.applyOpen(1, 43, 1000000, 2000000, 1500003));
    TEST_ASSERT_FALSE(net.applyClose(1, 42, 1500004));
    TEST_ASSERT_TRUE(net.vcs_[0].out.valve_open);
    TEST_ASSERT_TRUE(net.applyVcStopAll(1, 1500005));
    TEST_ASSERT_FALSE(net.applyOpen(1, 43, 1000000, 2000000, 1500006));
    TEST_ASSERT_FALSE(net.vcs_[0].out.valve_open);
}

static void test_live_delivery_switches_wire_targets_without_joining_frames(void)
{
    Rs485Network net;
    auto t = makeDefaultTopology();
    t.pcs[0].level_valid = true;
    t.pcs[0].level_ml = 12345;
    net.resync(t);
    net.step(t, 0);
    TEST_ASSERT_TRUE(net.applyOpen(1, 42, 10000000, 20000000, 10000));
    irr_msg_status_ack_t vc{};
    TEST_ASSERT_TRUE(net.readVcStatus(1, 20000, &vc));
    TEST_ASSERT_EQUAL_UINT64(42, vc.operation_id);
    TEST_ASSERT_TRUE(vc.open && vc.lease_active);
    TEST_ASSERT_TRUE(net.applyPcStart(1, 0, 500000, 20000000, 10000000, 30000, 42));
    bool delivering = false;
    for (int64_t now = 40000; now < 3000000 && !delivering; now += 10000) {
        net.step(t, now);
        /* Alternating telemetry/status targets must retain idle boundaries. */
        TEST_ASSERT_TRUE(net.readVcStatus(1, now, &vc));
        int64_t level = 0;
        TEST_ASSERT_TRUE(net.readPcLevel(1, now, &level));
        irr_pc_outputs_t pc{};
        TEST_ASSERT_TRUE(net.pcOutputs(1, &pc));
        delivering = pc.pump_on && pc.valve_open;
    }
    TEST_ASSERT_TRUE(delivering);
    TEST_ASSERT_TRUE(net.applyPcStop(1, 42, 3000000));
    TEST_ASSERT_TRUE(net.applyClose(1, 42, 3000000));
    net.step(t, 3010000);
    irr_pc_outputs_t pc{};
    TEST_ASSERT_TRUE(net.pcOutputs(1, &pc));
    TEST_ASSERT_FALSE(pc.pump_on);
    TEST_ASSERT_FALSE(pc.valve_open);
}

static void test_timeout_retains_response_and_drains_before_another_target(void)
{
    Rs485Network net;
    auto t = makeDefaultTopology();
    net.resync(t);
    net.step(t, 0);
    DriverFaults faults;
    faults.de_turnaround_ticks = 400;
    TEST_ASSERT_TRUE(net.setVcDriverFaults(1, faults));
    TEST_ASSERT_FALSE(net.applyOpen(1, 42, 1000000, 2000000, 1000));
    TEST_ASSERT_TRUE(net.vcs_[0].node.pending);
    TEST_ASSERT_EQUAL_UINT64(42, net.vcs_[0].core.operation_id);
    TEST_ASSERT_EQUAL_UINT32(0, net.vcs_[0].node.tx_frames);
    TEST_ASSERT_TRUE(net.setVcDriverFaults(1, DriverFaults{}));
    TEST_ASSERT_TRUE(net.applyPcStart(1, 0, 5000, 60000000, 30000000, 2000, 42));
    TEST_ASSERT_FALSE(net.vcs_[0].node.pending);
    TEST_ASSERT_EQUAL_UINT32(1, net.vcs_[0].node.tx_frames);
    /* A late original response cannot acknowledge a different exchange. */
    TEST_ASSERT_EQUAL_UINT64(42, net.pcs_[0].core.active_operation_id);
    TEST_ASSERT_TRUE(net.applyOpen(1, UINT64_C(42), 3000));
    TEST_ASSERT_EQUAL_INT64(1001000, net.vcs_[0].core.lease_expiry_us);
    TEST_ASSERT_EQUAL_INT64(2001000, net.vcs_[0].core.hard_deadline_us);
    /* Changed explicit intent is still a conflict, never a cached success. */
    TEST_ASSERT_FALSE(net.applyOpen(1, 42, 900000, 2000000, 4000));
    TEST_ASSERT_TRUE(net.applyOpen(1, UINT64_C(42), 5000));
    TEST_ASSERT_EQUAL_INT64(1001000, net.vcs_[0].core.lease_expiry_us);
}

static void test_model_sessions_require_explicit_bounded_reset_qualification(void)
{
    Rs485Network net;
    auto t = makeDefaultTopology();
    t.pcs[0].pump_on = true; /* physical UI hints are not controller outputs */
    Rs485Network::ModelSessionEvidence e{};
    TEST_ASSERT_FALSE(net.configureModelSessions(true, 7, 100, 50));
    net.resync(t);
    TEST_ASSERT_FALSE(net.pcModelSession(1, 0, &e));
    TEST_ASSERT_FALSE(net.configureModelSessions(false, 7, 100, 50));
    TEST_ASSERT_FALSE(net.configureModelSessions(true, 0, 100, 50));
    TEST_ASSERT_FALSE(net.configureModelSessions(true, 7, 0, 50));
    TEST_ASSERT_FALSE(net.configureModelSessions(true, 7, 100, -1));
    TEST_ASSERT_FALSE(net.configureModelSessions(true, 7, IRR_TIME_NEVER, 50));
    TEST_ASSERT_TRUE(net.configureModelSessions(true, 7, 100, 50));
    TEST_ASSERT_FALSE(net.configureModelSessions(true, 8, 100, 50));
    TEST_ASSERT_FALSE(net.pcModelSession(2, 0, &e));
    TEST_ASSERT_FALSE(net.pcModelSession(1, 0, nullptr));
    net.step(t, 10);
    TEST_ASSERT_TRUE(net.pcModelSession(1, 10, &e));
    TEST_ASSERT_TRUE(e.qualified);
    TEST_ASSERT_FALSE(e.bootstrap_zero);
    for (int64_t now = 35; now <= 110; now += 25) net.step(t, now);
    TEST_ASSERT_TRUE(net.pcModelSession(0x80000001u, 115, &e));
    TEST_ASSERT_EQUAL_UINT64(Rs485Network::kModelSessionDomain, e.domain);
    TEST_ASSERT_EQUAL_UINT64(7, e.generation);
    TEST_ASSERT_EQUAL_INT64(110, e.sampled_us); /* reads never refresh acquisition */
    TEST_ASSERT_EQUAL_UINT64(0, e.flow_pulses);
    TEST_ASSERT_TRUE(e.qualified);
    TEST_ASSERT_TRUE(e.bootstrap_zero);
    irr_pc_outputs_t outputs{};
    TEST_ASSERT_TRUE(net.pcOutputs(1, &outputs));
    TEST_ASSERT_FALSE(outputs.pump_on);
    TEST_ASSERT_FALSE(outputs.valve_open);
    TEST_ASSERT_TRUE(net.pcModelSession(1, 161, &e));
    TEST_ASSERT_FALSE(e.qualified);
    net.step(t, 162);
    TEST_ASSERT_TRUE(net.pcModelSession(1, 162, &e));
    TEST_ASSERT_FALSE(e.qualified); /* no blind requalification */
    net.resync(t);
    TEST_ASSERT_FALSE(net.pcModelSession(1, 162, &e));
    TEST_ASSERT_FALSE(net.configureModelSessions(true, 7, 100, 50));
    TEST_ASSERT_TRUE(net.configureModelSessions(true, 8, 100, 50));
}

static void test_model_session_faults_and_identity_loss_are_sticky(void)
{
    for (unsigned fault = 0; fault < 8; ++fault) {
        Rs485Network net;
        auto t = makeDefaultTopology();
        net.resync(t);
        TEST_ASSERT_TRUE(net.configureModelSessions(true, 9, 10, 50));
        net.step(t, 10);
        net.step(t, 20);
        auto healthy = t;
        switch (fault) {
        case 0: t.pcs[0].fault_water_meter = true; break;
        case 1: t.pcs[0].fault_pump = true; break;
        case 2: t.pcs[0].fault_rs485 = true; break;
        case 3: t.pcs.clear(); break;
        case 4: std::snprintf(t.pcs[0].serial, sizeof(t.pcs[0].serial), "PC-0002"); break;
        case 5: t.wc.fault_rs485 = true; break;
        case 6: t.pcs.push_back(t.pcs[0]); break;
        case 7: break; /* repeated acquisition time */
        }
        net.step(t, fault == 7 ? 20 : 30);
        Rs485Network::ModelSessionEvidence e{};
        TEST_ASSERT_TRUE(net.pcModelSession(1, 30, &e));
        TEST_ASSERT_FALSE(e.qualified);
        TEST_ASSERT_FALSE(e.bootstrap_zero);
        net.step(healthy, 40);
        TEST_ASSERT_TRUE(net.pcModelSession(1, 40, &e));
        TEST_ASSERT_FALSE(e.qualified);
    }
    Rs485Network net;
    auto t = makeDefaultTopology();
    t.pcs.push_back(t.pcs[0]);
    net.resync(t);
    TEST_ASSERT_FALSE(net.configureModelSessions(true, 9, 10, 50));
    t.pcs.clear();
    net.resync(t);
    TEST_ASSERT_FALSE(net.configureModelSessions(true, 9, 10, 50));
}

static void test_model_session_never_bootstraps_after_dispatch(void)
{
    Rs485Network net;
    auto t = makeDefaultTopology();
    net.resync(t);
    TEST_ASSERT_TRUE(net.configureModelSessions(true, 10, 10, 50000));
    net.step(t, 1000);
    net.step(t, 2000);
    Rs485Network::ModelSessionEvidence e{};
    TEST_ASSERT_TRUE(net.pcModelSession(1, 2000, &e));
    TEST_ASSERT_TRUE(e.bootstrap_zero);
    TEST_ASSERT_TRUE(net.applyPcStart(1, 0, 5000, 60000000, 30000000, 2000, 42));
    TEST_ASSERT_TRUE(net.pcModelSession(1, 2000, &e));
    TEST_ASSERT_FALSE(e.bootstrap_zero);
    for (int64_t now = 3000; now <= 2003000; now += 10000) net.step(t, now);
    TEST_ASSERT_TRUE(net.pcModelSession(1, 2003000, &e));
    TEST_ASSERT_TRUE(e.qualified);
    TEST_ASSERT_TRUE(e.flow_pulses > 0);
    TEST_ASSERT_TRUE(net.applyPcStop(1, 42, 2003000));
    net.step(t, 2013000);
    net.step(t, 2023000);
    TEST_ASSERT_TRUE(net.pcModelSession(1, 2023000, &e));
    TEST_ASSERT_TRUE(e.qualified);
    TEST_ASSERT_FALSE(e.bootstrap_zero);
    irr_pc_outputs_t out{};
    TEST_ASSERT_TRUE(net.pcOutputs(1, &out));
    TEST_ASSERT_FALSE(out.pump_on);
    TEST_ASSERT_FALSE(out.valve_open);
    net.resync(t); /* actual reset drops the cumulative counter, never renews old proof */
    net.step(t, 2033000);
    TEST_ASSERT_FALSE(net.pcModelSession(1, 2033000, &e));
    TEST_ASSERT_FALSE(net.configureModelSessions(true, 11, 10, 50000));
}

static void test_last_transport_token_is_valid_then_fences_without_rollover()
{
    Rs485Network net; SimTopology topology = makeDefaultTopology();
    net.resync(topology); net.step(topology, 0);
    net.master_.tx_seq = UINT16_MAX - 1u;
    irr_msg_pc_status_ack_t status{};
    TEST_ASSERT_TRUE(net.readPcStatus(1, 0, &status));
    TEST_ASSERT_EQUAL_UINT16(UINT16_MAX, net.master_.tx_seq);
    TEST_ASSERT_EQUAL_INT(IRR_MASTER_TX_OK, net.transportFault());
    TEST_ASSERT_FALSE(net.readPcStatus(1, 1000, &status));
    TEST_ASSERT_EQUAL_INT(IRR_MASTER_TX_EXHAUSTED, net.transportFault());
    TEST_ASSERT_FALSE(net.readPcStatus(1, 2000, &status));
    TEST_ASSERT_EQUAL_UINT16(UINT16_MAX, net.master_.tx_seq);
    irr_wc_topology_t projected{};
    TEST_ASSERT_TRUE(net.snapshot(&projected)); TEST_ASSERT_TRUE(projected.wc_fault_rs485);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_last_transport_token_is_valid_then_fences_without_rollover);
    RUN_TEST(test_discovery_snapshot);
    RUN_TEST(test_multi_pc_discovery);
    RUN_TEST(test_pc_fault_rs485_offline);
    RUN_TEST(test_command_over_bus);
    RUN_TEST(test_empty_network);
    RUN_TEST(test_pc_level_telemetry_roundtrip);
    RUN_TEST(test_pc_feedback_requires_matching_operation);
    RUN_TEST(test_pc_feedback_never_substitutes_private_state_for_wire_status);
    RUN_TEST(test_wire_refusals_are_not_delivery_acknowledgements);
    RUN_TEST(test_command_ack_requires_every_tuple_field);
    RUN_TEST(test_wire_lease_expiry_and_replay_fence);
    RUN_TEST(test_live_delivery_switches_wire_targets_without_joining_frames);
    RUN_TEST(test_timeout_retains_response_and_drains_before_another_target);
    RUN_TEST(test_model_sessions_require_explicit_bounded_reset_qualification);
    RUN_TEST(test_model_session_faults_and_identity_loss_are_sticky);
    RUN_TEST(test_model_session_never_bootstraps_after_dispatch);
    return UNITY_END();
}
