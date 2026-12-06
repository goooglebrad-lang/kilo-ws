/**
 * @file rs485_network.cpp
 * @brief Implementation of the simulated RS-485 network (see
 *        rs485_network.h).
 * @req SIM-T-007
 * @req FLT-T-003
 */

#include "sim/world/rs485_network.h"

#include <cstdio>
#include <cstring>

#include "shared/comm/discovery.h"
#include "shared/comm/link.h"

namespace irr {

namespace {

/** @brief Parse a "VC-%04d" serial; returns 0 when it does not match. */
uint32_t serial_from_string(const char *s)
{
    unsigned int v = 0;
    if (std::sscanf(s, "VC-%u", &v) != 1) {
        return 0;
    }
    return (uint32_t)v;
}

/** @brief Parse a "PC-%04d" serial; returns 0 when it does not match. */
uint32_t pc_serial_from_string(const char *s)
{
    unsigned int v = 0;
    if (std::sscanf(s, "PC-%u", &v) != 1) {
        return 0;
    }
    return (uint32_t)v;
}

/** @brief Pack an empty message of the given type into a payload buffer. */
void pack_msg(irr_msg_type_t type, uint8_t *payload, uint8_t *payload_len)
{
    irr_msg_t m;
    std::memset(&m, 0, sizeof(m));
    m.type = type;
    size_t len = 0;
    (void)irr_msg_pack(&m, payload, IRR_CODEC_MAX_SIZE, &len);
    *payload_len = (uint8_t)len;
}

} /* namespace */

/**
 * @brief Rebuild the bus and controller cores to match @p topo, then run
 *        discovery.
 */
void Rs485Network::resync(const SimTopology &topo)
{
    model_session_.qualified = false;
    model_session_.bootstrap_zero = false;
    model_configured_ = false;
    model_reset_witness_ = false;
    model_dispatched_ = false;
    pcs_.clear();
    vcs_.clear();
    ran_ = false;
    wc_fault_rs485_ = topo.wc.fault_rs485;
    wc_fault_config_flash_ = topo.wc.fault_config_flash;
    wc_fault_oled_ = topo.wc.fault_oled;
    wc_fault_buzzer_ = topo.wc.fault_buzzer;
    crc_errors_ = 0;
    retries_ = 0;
    last_valid_response_us_ = -1;
    last_valid_response_age_us_ = -1;
    last_step_us_ = 0;
    std::memset(&bus_, 0, sizeof(bus_));
    irr_bus_init(&bus_);
    (void)irr_bus_add_node(&bus_, IRR_LINK_ADDR_MASTER);
    for (uint8_t i = 0; i < IRR_WC_MAX_LINES; i++) {
        line_network_type_[i] = IRR_WC_NET_PYRAMID;
    }

    if (topo.pcs.empty()) {
        return;
    }
    for (const LineState &line : topo.pcs[0].lines) {
        if (line.id >= 1 && line.id <= (int)IRR_WC_MAX_LINES) {
            line_network_type_[line.id - 1] = (uint8_t)line.network_type;
        }
    }

    /* Every PC is a discoverable bus node (role=PC). */
    for (const PcState &pc : topo.pcs) {
        PcNode node;
        node.serial = pc_serial_from_string(pc.serial);
        node.pc_id = pc.id;
        node.fault_rs485 = pc.fault_rs485;
        node.fault_leak = pc.fault_leak;
        node.fault_config_storage = pc.fault_config_storage;
        node.fault_pump = pc.fault_pump;
        node.fault_valve = pc.fault_valve;
        node.fault_water_meter = pc.fault_water_meter;
        node.fault_flow = pc.fault_flow;
        node.active_pump = pc.active_pump;
        node.present = node.serial != 0;
        pcs_.push_back(node);
    }

    /* Every VC of every PC's every line is a bus node (role=VC), capped at the
     * system bound (max 32 VCs across all PCs). */
    size_t total_vcs = 0;
    for (const PcState &pc : topo.pcs) {
        for (const LineState &line : pc.lines) {
            if (total_vcs >= IRR_WC_MAX_VCS) {
                break;
            }
            for (const VcState &vs : line.vcs) {
                if (total_vcs >= IRR_WC_MAX_VCS) {
                    break;
                }
                VcNode node;
                node.serial = serial_from_string(vs.serial);
                node.pc_id = pc.id;
                node.line_id = line.id;
                node.vc_id = vs.id;
                node.present = node.serial != 0;
                copySensors(node, vs);
                vcs_.push_back(node);
                total_vcs++;
            }
        }
    }

    if (pcs_.empty() && vcs_.empty()) {
        /* The sim defines four networks even with zero devices. */
        ran_ = true;
        return;
    }

    runDiscovery();

    /* Build the real bus with the assigned addresses and boot each core. */
    std::memset(&bus_, 0, sizeof(bus_));
    irr_bus_init(&bus_);
    (void)irr_bus_add_node(&bus_, IRR_LINK_ADDR_MASTER);
    irr_bus_byte_link_init(&master_link_, &master_link_ctx_, &bus_,
                           IRR_LINK_ADDR_MASTER);
    irr_master_init(&master_, &master_link_, IRR_LINK_ADDR_MASTER);
    transport_fault_ = IRR_MASTER_TX_OK;
    bool all_pc_reset = true;
    for (PcNode &pc : pcs_) {
        if (pc.address == 0) {
            pc.present = false;
            all_pc_reset = false;
            continue;
        }
        (void)irr_bus_add_node(&bus_, pc.address);
        irr_pc_config_t pcfg;
        irr_pc_config_default(&pcfg);
        irr_pc_init(&pc.core, &pcfg);
        if (!irr_pc_reset(&pc.core, 0)) all_pc_reset = false;
        irr_pc_node_init(&pc.node_ctx, &pc.core, pc.serial);
        const PcState &ps = topo.pcs[(size_t)(&pc - pcs_.data())];
        pc.node_ctx.level_ml = ps.level_ml;
        pc.node_ctx.level_valid = ps.level_valid;
        irr_bus_byte_link_init(&pc.link, &pc.link_ctx, &bus_, pc.address);
        irr_node_init(&pc.node, &pc.link, pc.address, irr_pc_node_apply,
                      &pc.node_ctx);
        irr_node_set_apply_from(&pc.node, irr_pc_node_apply_from);
    }
    for (VcNode &vc : vcs_) {
        if (vc.address == 0) {
            vc.present = false;
            continue;
        }
        (void)irr_bus_add_node(&bus_, vc.address);
        irr_vc_config_t cfg;
        irr_vc_config_default(&cfg);
        irr_vc_init(&vc.core, &cfg);
        irr_vc_boot(&vc.core, vc.address, 0);
        vc.node_ctx.core = &vc.core;
        vc.node_ctx.serial = vc.serial;
        vc.node_ctx.lease_us = kLeaseUs;
        irr_bus_byte_link_init(&vc.link, &vc.link_ctx, &bus_, vc.address);
        irr_node_init(&vc.node, &vc.link, vc.address, irr_vc_node_apply,
                      &vc.node_ctx);
    }
    ran_ = true;
    model_reset_witness_ = all_pc_reset; /* queues cleared and core reset witnessed */
}

bool Rs485Network::configureModelSessions(bool qualified, uint64_t generation,
                                         irr_time_us quiet_us, irr_time_us max_age_us)
{
    if (!qualified || !ran_ || !model_reset_witness_ || model_configured_ ||
        model_dispatched_ || last_step_us_ != 0 || generation == 0 ||
        generation == previous_model_generation_ || quiet_us <= 0 ||
        quiet_us == IRR_TIME_NEVER || max_age_us <= 0 || max_age_us == IRR_TIME_NEVER ||
        pcs_.size() != 1 || !pcs_[0].present || pcs_[0].address == 0) return false;
    model_session_ = ModelSessionEvidence{};
    model_session_.pc_serial = pcs_[0].serial | UINT32_C(0x80000000);
    model_session_.generation = generation;
    model_session_.qualified = true;
    previous_model_generation_ = generation;
    model_configured_ = true;
    model_quiet_us_ = quiet_us;
    model_max_age_us_ = max_age_us;
    model_first_sample_us_ = IRR_TIME_NEVER;
    return true;
}

void Rs485Network::observeModelSession(const SimTopology &topo, int64_t now_us)
{
    if (!model_configured_ || !model_session_.qualified) return;
    const PcNode &pc = pcs_[0];
    const PcState *ps = findPcState(topo, pc.pc_id);
    const bool sampled = model_session_.sampled_us != IRR_TIME_NEVER;
    const bool off = !pc.out.pump_on && !pc.out.valve_open;
    if (topo.pcs.size() != 1 || ps == nullptr ||
        pc_serial_from_string(ps->serial) != pc.serial || topo.wc.fault_rs485 ||
        !pc.present || pc.address == 0 || pc.fault_rs485 || pc.fault_leak ||
        pc.fault_config_storage || pc.fault_pump || pc.fault_valve ||
        pc.fault_water_meter || pc.fault_flow || pc.fault_pressure_diff ||
        pc.faults.overrun || pc.faults.teardrop || pc.faults.de_turnaround_ticks ||
        pc.faults.adc_latency_ticks || !pc.in.flow_sensor_ok ||
        pc.out.fault != IRR_PC_FAULT_NONE || now_us < 0 || now_us == IRR_TIME_NEVER ||
        (sampled && (now_us <= model_session_.sampled_us ||
            now_us - model_session_.sampled_us > model_max_age_us_ ||
            pc.in.flow_pulses < model_session_.flow_pulses)) ||
        (!model_dispatched_ && (!off || pc.core.active_operation_id != 0 ||
            pc.in.flow_pulses != 0))) {
        model_session_.qualified = false;
        model_session_.bootstrap_zero = false;
        return;
    }
    if (!sampled) model_first_sample_us_ = pc.in.now_us;
    model_session_.sampled_us = pc.in.now_us;
    model_session_.flow_pulses = pc.in.flow_pulses;
    model_session_.bootstrap_zero = !model_dispatched_ && sampled && off &&
        now_us - model_first_sample_us_ >= model_quiet_us_;
}

bool Rs485Network::pcModelSession(uint32_t serial, irr_time_us now_us,
                                 ModelSessionEvidence *out)
{
    if (out == nullptr || !model_configured_ ||
        (serial | UINT32_C(0x80000000)) != model_session_.pc_serial) return false;
    if (model_session_.sampled_us != IRR_TIME_NEVER &&
        (now_us < model_session_.sampled_us || now_us == IRR_TIME_NEVER ||
         now_us - model_session_.sampled_us > model_max_age_us_)) {
        model_session_.qualified = false;
        model_session_.bootstrap_zero = false;
    }
    *out = model_session_;
    return true;
}

/** @brief Run HELLO/HELLO_ACK discovery and assign bus addresses. */
void Rs485Network::runDiscovery()
{
    /* Combined responder list: PCs first, then VCs, present nodes only. */
    struct Resp {
        irr_dev_role_t role;
        uint32_t serial;
        size_t idx; /* index into pcs_ (role=PC) or vcs_ (role=VC) */
    };
    std::vector<Resp> resp;
    resp.reserve(pcs_.size() + vcs_.size());
    for (size_t i = 0; i < pcs_.size(); i++) {
        if (pcs_[i].present) {
            resp.push_back({IRR_DEV_ROLE_PC, pcs_[i].serial, i});
        }
    }
    for (size_t i = 0; i < vcs_.size(); i++) {
        if (vcs_[i].present) {
            resp.push_back({IRR_DEV_ROLE_VC, vcs_[i].serial, i});
        }
    }
    if (resp.size() > IRR_DISCOVERY_MAX_DEVICES) {
        resp.resize(IRR_DISCOVERY_MAX_DEVICES);
    }
    const size_t n = resp.size();

    /* Throwaway bus for the on-wire search: master + one node per device (the
     * temporary address is only used to route HELLO responses; the real address
     * is assigned by irr_discovery_assign from the serials learned over the
     * wire). */
    irr_bus_t dbus;
    irr_bus_init(&dbus);
    (void)irr_bus_add_node(&dbus, IRR_LINK_ADDR_MASTER);
    for (size_t i = 0; i < n; i++) {
        (void)irr_bus_add_node(&dbus, (uint8_t)(i + 1));
    }

    /* Master broadcasts HELLO. */
    uint8_t payload[IRR_CODEC_MAX_SIZE];
    uint8_t payload_len = 0;
    pack_msg(IRR_MSG_HELLO, payload, &payload_len);
    irr_link_frame_t hello;
    std::memset(&hello, 0, sizeof(hello));
    hello.dst = IRR_LINK_ADDR_BROADCAST;
    hello.src = IRR_LINK_ADDR_MASTER;
    std::memcpy(hello.payload, payload, payload_len);
    hello.payload_len = payload_len;
    uint8_t frame[IRR_LINK_FRAME_MAX];
    size_t frame_len = 0;
    if (irr_link_frame_pack(&hello, frame, sizeof(frame), &frame_len) !=
        IRR_LINK_OK) {
        return;
    }
    (void)irr_bus_send(&dbus, IRR_LINK_ADDR_MASTER, frame, (uint8_t)frame_len);

    uint32_t serials[IRR_DISCOVERY_MAX_DEVICES];
    uint8_t roles[IRR_DISCOVERY_MAX_DEVICES];
    uint8_t resp_idx[IRR_DISCOVERY_MAX_DEVICES];
    uint8_t count = 0;
    std::vector<bool> pending(n, false);

    /* Drive the bus: devices answer HELLO with HELLO_ACK (serial + role); the
     * master collects. */
    for (int step = 0; step < 400 && count < (uint8_t)n; step++) {
        irr_bus_step(&dbus);

        for (size_t i = 0; i < n; i++) {
            irr_bus_node_t *node = irr_bus_node(&dbus, (uint8_t)(i + 1));
            if (node != nullptr && node->rx_state == IRR_BUS_RX_FRAME) {
                irr_link_frame_t rf;
                if (irr_link_frame_unpack(node->rx_buf, node->rx_len, &rf) ==
                        IRR_LINK_OK &&
                    irr_link_frame_is_for(&rf, (uint8_t)(i + 1))) {
                    irr_msg_t rm;
                    if (irr_msg_unpack(rf.payload, rf.payload_len, &rm) ==
                            IRR_CODEC_OK &&
                        rm.type == IRR_MSG_HELLO) {
                        pending[i] = true;
                    }
                }
                node->rx_state = IRR_BUS_RX_IDLE;
            }
            if (pending[i] && irr_bus_idle(&dbus) && dbus.idle_ticks > 0u) {
                uint8_t ap[IRR_CODEC_MAX_SIZE];
                size_t apl = 0;
                irr_msg_t ack;
                std::memset(&ack, 0, sizeof(ack));
                ack.type = IRR_MSG_HELLO_ACK;
                ack.u.hello_ack.serial = resp[i].serial;
                ack.u.hello_ack.role = (uint8_t)resp[i].role;
                (void)irr_msg_pack(&ack, ap, sizeof(ap), &apl);
                irr_link_frame_t af;
                std::memset(&af, 0, sizeof(af));
                af.dst = IRR_LINK_ADDR_MASTER;
                af.src = (uint8_t)(i + 1);
                std::memcpy(af.payload, ap, apl);
                af.payload_len = (uint8_t)apl;
                uint8_t ab[IRR_LINK_FRAME_MAX];
                size_t abl = 0;
                if (irr_link_frame_pack(&af, ab, sizeof(ab), &abl) ==
                    IRR_LINK_OK) {
                    (void)irr_bus_send(&dbus, (uint8_t)(i + 1), ab,
                                       (uint8_t)abl);
                    pending[i] = false;
                }
            }
        }

        irr_bus_node_t *master = irr_bus_node(&dbus, IRR_LINK_ADDR_MASTER);
        if (master != nullptr && master->rx_state == IRR_BUS_RX_FRAME) {
            irr_link_frame_t rf;
            if (irr_link_frame_unpack(master->rx_buf, master->rx_len, &rf) ==
                    IRR_LINK_OK &&
                rf.src != IRR_LINK_ADDR_MASTER) {
                irr_msg_t rm;
                if (irr_msg_unpack(rf.payload, rf.payload_len, &rm) ==
                        IRR_CODEC_OK &&
                    rm.type == IRR_MSG_HELLO_ACK &&
                    count < IRR_DISCOVERY_MAX_DEVICES) {
                    size_t ri = (size_t)(rf.src - 1u);
                    if (ri < n) {
                        serials[count] = resp[ri].serial;
                        roles[count] = (uint8_t)resp[ri].role;
                        resp_idx[count] = (uint8_t)ri;
                        count++;
                    }
                }
            }
            master->rx_state = IRR_BUS_RX_IDLE;
        }
    }

    irr_discovery_device_t devs[IRR_DISCOVERY_MAX_DEVICES];
    std::memset(devs, 0, sizeof(devs));
    for (uint8_t i = 0; i < count; i++) {
        /* Role-qualified serial: PCs occupy the high half of the serial space
         * so a PC-%04d and a VC-%04d sharing a numeric suffix never collide in
         * the trie (sequential addresses + role reported separately, D5
         * fallback). */
        devs[i].serial = (roles[i] == IRR_DEV_ROLE_PC)
                             ? (serials[i] | 0x80000000u)
                             : serials[i];
    }
    (void)irr_discovery_assign(devs, count);

    for (uint8_t i = 0; i < count; i++) {
        if (devs[i].duplicate || devs[i].addr == 0) {
            continue;
        }
        const Resp &r = resp[resp_idx[i]];
        if (r.role == IRR_DEV_ROLE_PC) {
            pcs_[r.idx].address = devs[i].addr;
        } else {
            vcs_[r.idx].address = devs[i].addr;
        }
    }
}

/**
 * @brief Feed each core its peripheral inputs and advance it one step.
 */
void Rs485Network::step(const SimTopology &topo, int64_t now_us)
{
    if (!ran_) {
        return;
    }
    wc_fault_rs485_ = topo.wc.fault_rs485;
    const int64_t dt_us = (last_step_us_ == 0) ? 0 : (now_us - last_step_us_);
    last_step_us_ = now_us;

    for (VcNode &vc : vcs_) {
        const VcState *vs = findVcState(topo, vc.pc_id, vc.line_id, vc.vc_id);
        if (vs == nullptr) {
            continue;
        }
        copySensors(vc, *vs);
        vc.moisture_capture_us = now_us;
        vc.moisture_captured = true;
        buildInputs(vc, *vs, now_us);
        irr_vc_step(&vc.core, &vc.in, &vc.out);
        crc_errors_ += vc.node.rx_errors;
    }
    for (PcNode &pc : pcs_) {
        const PcState *ps = findPcState(topo, pc.pc_id);
        if (ps == nullptr || !pc.present || pc.address == 0) {
            continue;
        }
        /* Reflect live fault injection + pump selection without a full resync. */
        pc.fault_rs485 = ps->fault_rs485;
        pc.fault_leak = ps->fault_leak;
        pc.fault_config_storage = ps->fault_config_storage;
        pc.fault_pump = ps->fault_pump;
        pc.fault_valve = ps->fault_valve;
        pc.fault_water_meter = ps->fault_water_meter;
        pc.fault_flow = ps->fault_flow;
        pc.active_pump = ps->active_pump;
        pc.node_ctx.level_ml = ps->level_ml;
        pc.node_ctx.level_valid = ps->level_valid;

        buildPcInputs(pc, *ps, now_us);
        irr_pc_step(&pc.core, &pc.in, &pc.out);

        /* Runtime-derived flow / pressure / pump resource state. */
        pc.delivered_ml = (int64_t)(pc.out.lifetime_ul / 1000u);
        pc.pressure1_pa = pc.in.pressure_in_pa.value;
        pc.pressure2_pa = pc.in.pressure_out_pa.value;
        pc.flow_ml_min = pc.in.flow_lps.value > 0
            ? (int32_t)((pc.in.flow_lps.value * 60000) / 1000) /* 0.001 L/s -> ml/min */
            : 0;
        /* PRESS1/PRESS2 mutual difference > 5% span => pressure diagnostic. */
        if (pc.pressure1_pa > 0) {
            pc.fault_pressure_diff = (pc.pressure1_pa - pc.pressure2_pa) > (pc.pressure1_pa / 20);
        } else {
            pc.fault_pressure_diff = false;
        }
        if (pc.out.pump_on) {
            if (!pc.pump_was_on) {
                pc.pump_cycles++;
                pc.pump_was_on = true;
            }
            if (dt_us > 0) {
                pc.pump_runtime_s += (uint32_t)((uint64_t)dt_us / 1000000u);
            }
        } else {
            pc.pump_was_on = false;
        }
        crc_errors_ += pc.node.rx_errors;
    }

    if (last_valid_response_us_ >= 0) {
        last_valid_response_age_us_ = now_us - last_valid_response_us_;
    }
    observeModelSession(topo, now_us);
}

/** @brief Copy sensor values and validity from topology into a VC node. */
void Rs485Network::copySensors(VcNode &vc, const VcState &vs)
{
    vc.light_lux = vs.light_lux;
    vc.temp_mc = vs.temp_mc;
    vc.pressure_pa = vs.pressure_pa;
    vc.light_valid = !vs.fault_light_sensor;
    vc.temp_valid = !vs.fault_temp_sensor;

    int64_t moisture = vs.moisture_pct;
    bool moisture_valid = !vs.fault_moisture_sensor;
    if (vc.faults.adc_latency_ticks > 0u) {
        /* Delay the ADC sample by N beats; while the pipeline is filling (and
         * for every delayed sample) the value is marked stale, surfacing the
         * existing VALID/STALE path instead of inventing freshness. */
        vc.adc_moisture[vc.adc_pos] = moisture;
        vc.adc_pos = (vc.adc_pos + 1u) % VcNode::kAdcRing;
        if (vc.adc_count < VcNode::kAdcRing) {
            vc.adc_count++;
        }
        size_t delay = vc.faults.adc_latency_ticks;
        if (delay >= VcNode::kAdcRing) {
            delay = VcNode::kAdcRing - 1u;
        }
        moisture_valid = false;
        if (vc.adc_count > delay) {
            size_t idx = (vc.adc_pos + VcNode::kAdcRing - delay) % VcNode::kAdcRing;
            moisture = vc.adc_moisture[idx];
        }
    }
    vc.moisture_pct = moisture;
    vc.moisture_valid = moisture_valid;
    vc.pressure_valid = vs.pressure_valid;
    vc.fault_valve = vs.fault_valve;
    vc.fault_pressure_sensor = vs.fault_pressure_sensor;
    vc.fault_temp_sensor = vs.fault_temp_sensor;
    vc.fault_light_sensor = vs.fault_light_sensor;
    vc.fault_moisture_sensor = vs.fault_moisture_sensor;

    /* Mirror the reading into the node context so TELEMETRY responses carry
     * the live soil-moisture value. */
    vc.node_ctx.moisture_pct = vc.moisture_pct;
    vc.node_ctx.moisture_valid = vc.moisture_valid;
}

/** @brief Build a VC core's peripheral inputs from its topology state. */
void Rs485Network::buildInputs(VcNode &vc, const VcState &vs, int64_t now_us)
{
    std::memset(&vc.in, 0, sizeof(vc.in));
    /* Fixed VC hardware has no mechanical position feedback. */
    vc.in.feedback_supported = false;

    const bool valid = !vs.fault_valve;
    vc.in.coil_current_ma.value = 0;
    vc.in.coil_current_ma.scale = 0;
    vc.in.coil_current_ma.quality = IRR_QUALITY_UNSUPPORTED;
    vc.in.coil_current_ma.timestamp_us = now_us;
    vc.in.coil_ok = valid;

    vc.in.supply_mv.value = 5000;
    vc.in.supply_mv.scale = 0;
    vc.in.supply_mv.quality = IRR_QUALITY_VALID;
    vc.in.supply_mv.timestamp_us = now_us;
    vc.in.supply_ok = true;

    vc.in.now_us = now_us;
}

/** @brief Advance a VC core one step using the current inputs. */
void Rs485Network::advance(VcNode &vc, int64_t now_us)
{
    /* Preserve sampled electrical faults; never manufacture position evidence. */
    vc.in.feedback_supported = false;
    vc.in.open_feedback = false;
    vc.in.closed_feedback = false;
    vc.in.coil_current_ma.quality = IRR_QUALITY_UNSUPPORTED;
    vc.in.coil_ok = !vc.fault_valve;
    vc.in.supply_mv.value = 5000;
    vc.in.supply_mv.quality = IRR_QUALITY_VALID;
    vc.in.supply_mv.timestamp_us = now_us;
    vc.in.supply_ok = true;
    vc.in.now_us = now_us;
    irr_vc_step(&vc.core, &vc.in, &vc.out);
}

/** @brief Serialize a bounded request/reply exchange over the half-duplex bus. */
bool Rs485Network::exchange(irr_node_t &node, uint8_t address,
                            const DriverFaults &faults, const irr_msg_t &request,
                            irr_msg_type_t response_type, int64_t now_us,
                            irr_msg_t *response, uint32_t device_id)
{
    if (transportFault() != IRR_MASTER_TX_OK) return false;
    const auto service_listeners = [&]() {
        for (auto &pc : pcs_) if (pc.present) irr_node_tick(&pc.node, now_us);
        for (auto &vc : vcs_) if (vc.present) irr_node_tick(&vc.node, now_us);
    };
    const auto settled = [&]() {
        if (!irr_bus_idle(&bus_) || bus_.idle_ticks < 2 || master_.parser.len != 0 ||
            master_link_.rx_available(master_link_.ctx) != 0) return false;
        for (auto &pc : pcs_)
            if (pc.present && (pc.node.pending || pc.node.parser.len != 0 ||
                pc.link.rx_available(pc.link.ctx) != 0)) return false;
        for (auto &vc : vcs_)
            if (vc.present && (vc.node.pending || vc.node.parser.len != 0 ||
                vc.link.rx_available(vc.link.ctx) != 0)) return false;
        return true;
    };
    /* A previous timeout leaves its response owned by the node. Drain it and
     * finalize every listener's parser before another target may transmit. */
    for (int i = 0; i < 300 && !settled(); ++i) {
        irr_bus_step(&bus_);
        service_listeners();
        irr_msg_t ignored{};
        (void)irr_master_receive(&master_, &ignored);
        if (transportFault() != IRR_MASTER_TX_OK) return false;
    }
    if (!settled()) {
        retries_++;
        return false;
    }
    uint16_t session = 0, seq = 0;
    const auto sent = irr_master_send_msg_token_status(&master_, address, &request, &session, &seq);
    if (sent != IRR_MASTER_TX_OK) {
        if (sent == IRR_MASTER_TX_EXHAUSTED || sent == IRR_MASTER_TX_INVALID_SESSION ||
            sent == IRR_MASTER_TX_LINK_FAULT) transport_fault_ = sent;
        retries_++;
        return false;
    }
    bool overrun = faults.overrun;
    unsigned de_delay = faults.de_turnaround_ticks;
    const bool tx_fault = node.tx_fault;
    for (int i = 0; i < 300; ++i) {
        irr_bus_node_t *sender = irr_bus_node(&bus_, address);
        if (faults.teardrop && sender != nullptr && sender->tx_active &&
            sender->tx_len > 0 && sender->tx_pos + 1u >= sender->tx_len) {
            irr_bus_abort_tx(&bus_, address);
        }
        irr_bus_step(&bus_);
        node.tx_fault = tx_fault || de_delay > 0;
        service_listeners();
        if (node.pending && de_delay > 0) --de_delay;
        node.tx_fault = tx_fault;
        if (overrun && sender != nullptr && sender->tx_active &&
            master_link_.rx_available(master_link_.ctx) > 0) {
            master_.parser.len = sizeof(master_.parser.buf);
            master_.parser.idle = 0;
            overrun = false;
        }
        irr_msg_t reply{};
        irr_master_rx_meta_t meta{};
        if (irr_master_receive_meta(&master_, &reply, &meta) &&
            meta.src == address && meta.dst == IRR_LINK_ADDR_MASTER &&
            meta.session == session && meta.seq == seq && reply.type == response_type) {
            if (response_type == IRR_MSG_TELEMETRY &&
                reply.u.telemetry.device_id != device_id) continue;
            if (response_type == IRR_MSG_COMMAND_RESULT) {
                uint64_t op = 0;
                switch (request.type) {
                case IRR_MSG_OPEN: op = request.u.vc_open.operation_id; break;
                case IRR_MSG_CLOSE: op = request.u.vc_close.operation_id; break;
                case IRR_MSG_VC_RENEW: op = request.u.vc_renew.operation_id; break;
                case IRR_MSG_PC_START: op = request.u.pc_start.operation_id; break;
                case IRR_MSG_PC_STOP: op = request.u.pc_stop.operation_id; break;
                case IRR_MSG_PC_RENEW: op = request.u.pc_renew.operation_id; break;
                default: break;
                }
                /* STOP_ALL is unscoped: its returned operation is observation,
                 * not a request tuple. All scoped commands require exact ID. */
                if (reply.u.command_result.command != request.type ||
                    (request.type != IRR_MSG_STOP_ALL &&
                     reply.u.command_result.operation_id != op)) continue;
            }
            last_valid_response_us_ = now_us;
            last_valid_response_age_us_ = 0;
            if (response != nullptr) *response = reply;
            return true;
        }
    }
    /* Timeout is uncertain; the node retains all queued/partial TX state. */
    retries_++;
    return false;
}

bool Rs485Network::sendCommand(VcNode &vc, const irr_msg_t &msg, int64_t now_us)
{
    model_dispatched_ = true;
    model_session_.bootstrap_zero = false;
    irr_msg_t reply{};
    const bool matched = exchange(vc.node, vc.address, vc.faults, msg,
                                  IRR_MSG_COMMAND_RESULT, now_us, &reply);
    advance(vc, now_us);
    return matched && reply.u.command_result.result <= 1;
}

/**
 * @brief Send an OPEN command to a VC over the bus.
 */
bool Rs485Network::applyOpen(uint32_t serial, int64_t now_us)
{
    VcNode *vc = findBySerial(serial);
    if (vc == nullptr) return false;
    if (vc->local_operation_id == 0) {
        if (next_local_operation_id_ == UINT64_MAX) return false;
        vc->local_operation_id = ++next_local_operation_id_;
    }
    return applyOpen(serial, vc->local_operation_id, kLeaseUs, kLeaseUs, now_us);
}

bool Rs485Network::applyOpen(uint32_t serial, uint64_t operation_id,
                            int64_t lease_us, int64_t max_total_us, int64_t now_us)
{
    VcNode *vc = findBySerial(serial);
    if (vc == nullptr || vc->address == 0 || lease_us <= 0 || max_total_us <= 0)
        return false;
    irr_msg_t msg{};
    msg.type = IRR_MSG_OPEN;
    msg.u.vc_open.operation_id = operation_id;
    msg.u.vc_open.lease_us = (uint64_t)lease_us;
    msg.u.vc_open.max_total_us = (uint64_t)max_total_us;
    if (vc->open_intent.operation_id != operation_id)
        vc->open_intent = msg.u.vc_open;
    return sendCommand(*vc, msg, now_us);
}

bool Rs485Network::applyOpen(uint32_t serial, uint64_t operation_id, int64_t now_us)
{
    VcNode *vc = findBySerial(serial);
    if (vc == nullptr || operation_id == IRR_OPERATION_ID_NONE ||
        vc->open_intent.operation_id != operation_id) return false;
    irr_msg_t msg{};
    msg.type = IRR_MSG_OPEN;
    msg.u.vc_open = vc->open_intent;
    return sendCommand(*vc, msg, now_us);
}

bool Rs485Network::applyRenew(uint32_t serial, uint64_t operation_id,
                             uint32_t renewal_seq, uint32_t permit_ms, int64_t now_us)
{
    VcNode *vc = findBySerial(serial);
    if (vc == nullptr || vc->address == 0) return false;
    irr_msg_t msg{};
    msg.type = IRR_MSG_VC_RENEW;
    msg.u.vc_renew.operation_id = operation_id;
    msg.u.vc_renew.renewal_seq = renewal_seq;
    msg.u.vc_renew.permit_ms = permit_ms;
    return sendCommand(*vc, msg, now_us);
}

/**
 * @brief Send a CLOSE command to a VC over the bus.
 */
bool Rs485Network::applyClose(uint32_t serial, int64_t now_us)
{
    VcNode *vc = findBySerial(serial);
    if (vc == nullptr) return false;
    const bool accepted = vc->local_operation_id == 0 ? applyVcStopAll(serial, now_us) :
        applyClose(serial, vc->local_operation_id, now_us);
    if (accepted) vc->local_operation_id = 0;
    return accepted;
}

bool Rs485Network::applyClose(uint32_t serial, uint64_t operation_id, int64_t now_us)
{
    VcNode *vc = findBySerial(serial);
    if (vc == nullptr || vc->address == 0) return false;
    irr_msg_t msg{};
    msg.type = IRR_MSG_CLOSE;
    msg.u.vc_close.operation_id = operation_id;
    return sendCommand(*vc, msg, now_us);
}

bool Rs485Network::applyVcStopAll(uint32_t serial, int64_t now_us)
{
    VcNode *vc = findBySerial(serial);
    if (vc == nullptr || vc->address == 0) return false;
    irr_msg_t msg{};
    msg.type = IRR_MSG_STOP_ALL;
    return sendCommand(*vc, msg, now_us);
}

bool Rs485Network::readVcStatus(uint32_t serial, int64_t now_us,
                              irr_msg_status_ack_t *out)
{
    VcNode *vc = findBySerial(serial);
    if (vc == nullptr || vc->address == 0 || out == nullptr) return false;
    irr_msg_t request{}, reply{};
    request.type = IRR_MSG_STATUS;
    if (!exchange(vc->node, vc->address, vc->faults, request,
                  IRR_MSG_STATUS_ACK, now_us, &reply)) return false;
    *out = reply.u.status_ack;
    return true;
}

/** @brief Send a PC command message and drive the bus to dispatch. */
bool Rs485Network::sendPcCommand(PcNode &pc, const irr_msg_t &msg,
                                 int64_t now_us)
{
    model_dispatched_ = true;
    model_session_.bootstrap_zero = false;
    if (pc.fault_rs485) return false;
    irr_msg_t reply{};
    return exchange(pc.node, pc.address, pc.faults, msg, IRR_MSG_COMMAND_RESULT,
                    now_us, &reply) && reply.u.command_result.result <= 1;
}

/**
 * @brief Send a PC START delivery command over the bus.
 */
bool Rs485Network::applyPcStart(uint32_t serial, uint8_t valve_index,
                                uint64_t volume_ul, int64_t deadline_us,
                                int64_t permit_us, int64_t now_us,
                                uint64_t operation_id)
{
    PcNode *pc = findPcBySerial(serial);
    if (pc == nullptr || pc->address == 0) {
        return false;
    }
    irr_msg_t m;
    std::memset(&m, 0, sizeof(m));
    m.type = IRR_MSG_PC_START;
    m.u.pc_start.operation_id = operation_id;
    m.u.pc_start.valve_index = valve_index;
    m.u.pc_start.volume_ul = volume_ul;
    if (now_us < 0 || deadline_us <= now_us || permit_us <= now_us ||
        deadline_us == IRR_TIME_NEVER || permit_us == IRR_TIME_NEVER ||
        (deadline_us - now_us) / 1000 > UINT32_MAX ||
        (permit_us - now_us) / 1000 > UINT32_MAX) return false;
    m.u.pc_start.timeout_ms = (uint32_t)((deadline_us - now_us) / 1000);
    m.u.pc_start.permit_ms = (uint32_t)((permit_us - now_us) / 1000);
    return sendPcCommand(*pc, m, now_us);
}

/**
 * @brief Send a PC STOP command over the bus.
 */
bool Rs485Network::applyPcStop(uint32_t serial, uint64_t operation_id,
                               int64_t now_us)
{
    PcNode *pc = findPcBySerial(serial);
    if (pc == nullptr || pc->address == 0) {
        return false;
    }
    irr_msg_t m;
    std::memset(&m, 0, sizeof(m));
    m.type = IRR_MSG_PC_STOP;
    m.u.pc_stop.operation_id = operation_id;
    return sendPcCommand(*pc, m, now_us);
}

/**
 * @brief Send a PC RENEW (permit extension) command over the bus.
 */
bool Rs485Network::applyPcRenew(uint32_t serial, uint64_t operation_id,
                                uint32_t renewal_seq, uint32_t permit_ms,
                                int64_t now_us)
{
    PcNode *pc = findPcBySerial(serial);
    if (pc == nullptr || pc->address == 0) {
        return false;
    }
    irr_msg_t m;
    std::memset(&m, 0, sizeof(m));
    m.type = IRR_MSG_PC_RENEW;
    m.u.pc_renew.operation_id = operation_id;
    m.u.pc_renew.renewal_seq = renewal_seq;
    m.u.pc_renew.permit_ms = permit_ms;
    return sendPcCommand(*pc, m, now_us);
}

/**
 * @brief Read the PC's LEVEL sensor over the wire (TELEMETRY).
 *                  the exchange failed.
 */
bool Rs485Network::readPcLevel(uint32_t serial, int64_t now_us,
                               int64_t *level_ml)
{
    PcNode *pc = findPcBySerial(serial);
    if (pc == nullptr || pc->address == 0) {
        return false;
    }
    if (pc->fault_rs485) return false;
    irr_msg_t request{}, reply{};
    request.type = IRR_MSG_TELEMETRY;
    if (!exchange(pc->node, pc->address, pc->faults, request,
                  IRR_MSG_TELEMETRY, now_us, &reply, pc->serial) ||
        reply.u.telemetry.quality != IRR_QUALITY_VALID) return false;
    if (level_ml != nullptr) *level_ml = reply.u.telemetry.value;
    return true;
}

bool Rs485Network::readPcStatus(uint32_t serial, int64_t now_us,
                                irr_msg_pc_status_ack_t *out)
{
    PcNode *pc = findPcBySerial(serial);
    if (pc == nullptr || !pc->present || pc->address == 0 ||
        pc->fault_rs485 || wc_fault_rs485_ || out == nullptr) return false;
    irr_msg_t request{}, reply{};
    request.type = IRR_MSG_PC_STATUS;
    if (!exchange(pc->node, pc->address, pc->faults, request,
                  IRR_MSG_PC_STATUS_ACK, now_us, &reply)) return false;
    const auto &status = reply.u.pc_status_ack;
    if (status.state > IRR_PC_STATE_FAULT || status.fault > IRR_PC_FAULT_ISOLATION ||
        status.dose_complete > 1 || status.dose_validity > IRR_VALIDITY_UNKNOWN)
        return false;
    *out = reply.u.pc_status_ack;
    return true;
}

/** @brief Wire-only operational feedback; raw Hall remains model-only. */
bool Rs485Network::pcFeedback(uint32_t serial, uint64_t operation_id,
                              bool *terminal, bool *fault,
                              bool *dose_complete, uint64_t *dose_ul,
                              irr_validity_t *dose_validity)
{
    irr_msg_pc_status_ack_t status{};
    if (!irr_operation_id_valid(operation_id) ||
        !readPcStatus(serial, last_step_us_, &status) ||
        status.operation_id != operation_id) {
        return false;
    }
    if (terminal != nullptr) {
        *terminal = (status.state == IRR_PC_STATE_STOPPED ||
                     status.state == IRR_PC_STATE_FAULT);
    }
    if (fault != nullptr) {
        *fault = (status.state == IRR_PC_STATE_FAULT ||
                  status.fault != IRR_PC_FAULT_NONE);
    }
    if (dose_complete != nullptr) {
        *dose_complete = status.dose_complete && status.fault == IRR_PC_FAULT_NONE &&
                         status.state != IRR_PC_STATE_FAULT;
    }
    if (dose_ul != nullptr) {
        *dose_ul = status.dose_validity == IRR_VALIDITY_VALID ?
            status.dose_ul : IRR_OPERATION_VOLUME_UNKNOWN;
    }
    if (dose_validity != nullptr) {
        *dose_validity = (irr_validity_t)status.dose_validity;
    }
    return true;
}

bool Rs485Network::pcFlowCounter(uint32_t serial, uint64_t operation_id,
                                 uint64_t *pulses, irr_time_us *sampled_us,
                                 irr_validity_t *validity)
{
    PcNode *pc = findPcBySerial(serial);
    if (pc == nullptr || !irr_operation_id_valid(operation_id) ||
        pc->core.active_operation_id != operation_id || pulses == nullptr ||
        sampled_us == nullptr || validity == nullptr) return false;
    *pulses = pc->in.flow_pulses;
    *sampled_us = pc->in.now_us;
    *validity = pc->in.flow_sensor_ok ? IRR_VALIDITY_VALID : IRR_VALIDITY_INVALID;
    return true;
}

/** @brief Read actual PC output pins from the simulated controller core. */
bool Rs485Network::pcOutputs(uint32_t serial, irr_pc_outputs_t *out) const
{
    if (out == nullptr) return false;
    for (const PcNode &pc : pcs_) {
        if (pc.serial == serial || (pc.serial | UINT32_C(0x80000000)) == serial) {
            *out = pc.out;
            return true;
        }
    }
    return false;
}

/** @brief Read a VC's observed soil moisture over the wire (TELEMETRY). */
bool Rs485Network::vcMoisturePct(uint32_t serial, int64_t now_us, int64_t *pct)
{
    VcNode *vc = findBySerial(serial);
    if (vc == nullptr) {
        return false;
    }
    irr_msg_telemetry_t t;
    if (!readTelemetry(*vc, now_us, &t)) {
        return false;
    }
    if (t.quality != IRR_QUALITY_VALID) {
        return false;
    }
    if (pct != nullptr) {
        *pct = t.value / 10; /* permille -> percent */
    }
    return true;
}

/**
 * @brief Read a VC's moisture telemetry with a local acquisition timestamp.
 */
bool Rs485Network::vcMoistureTelemetry(uint32_t serial, int64_t now_us,
                                       irr_telemetry_t *out)
{
    VcNode *vc = findBySerial(serial);
    if (vc == nullptr || out == nullptr || !vc->moisture_captured ||
        vc->moisture_capture_us < 0 || vc->moisture_capture_us > now_us) {
        return false;
    }
    irr_msg_telemetry_t t;
    if (!readTelemetry(*vc, now_us, &t) || t.quality != IRR_QUALITY_VALID) {
        return false;
    }
    out->value = t.value;
    out->scale = t.scale;
    out->quality = IRR_QUALITY_VALID; /* validated above, do not narrow wire enums */
    out->timestamp_us = vc->moisture_capture_us;
    return true;
}

/** @brief Send a TELEMETRY request and collect the VC reply. */
bool Rs485Network::readTelemetry(VcNode &vc, int64_t now_us,
                                 irr_msg_telemetry_t *out)
{
    irr_msg_t request{}, reply{};
    request.type = IRR_MSG_TELEMETRY;
    if (!exchange(vc.node, vc.address, vc.faults, request,
                  IRR_MSG_TELEMETRY, now_us, &reply, vc.serial)) return false;
    if (out != nullptr) *out = reply.u.telemetry;
    return true;
}

/** @brief Build a PC core's inputs from its topology state. */
void Rs485Network::buildPcInputs(PcNode &pc, const PcState &ps, int64_t now_us)
{
    std::memset(&pc.in, 0, sizeof(pc.in));
    const bool pumping = pc.out.pump_on;
    const bool delivering = pc.out.pump_on && pc.out.valve_open;

    /* Pressure follows the pump; flow is present only while metering. A leak
     * drops the outlet pressure (PRESS2) so PRESS1/PRESS2 disagree (D11/D26). */
    int64_t pressure = pumping ? ps.pressure_setpoint_pa : 0;
    int64_t pressure_out = pressure;
    if (pumping && ps.fault_leak) {
        pressure_out = pressure * 9 / 10;
    }
    pc.in.pressure_in_pa.value = pressure;
    pc.in.pressure_in_pa.quality = IRR_QUALITY_VALID;
    pc.in.pressure_out_pa.value = pressure_out;
    pc.in.pressure_out_pa.quality = IRR_QUALITY_VALID;

    pc.in.flow_lps.value = delivering ? 500 : 0; /* 0.5 L/s */
    pc.in.flow_lps.scale = -3;
    pc.in.flow_lps.quality = IRR_QUALITY_VALID;

    pc.in.tank_level.value = 1000; /* full tank */
    pc.in.tank_level.quality = IRR_QUALITY_VALID;

    pc.in.main_pump_current_ma.value = pumping ? 200 : 0;
    pc.in.main_pump_current_ma.quality = IRR_QUALITY_VALID;
    pc.in.reserve_pump_current_ma.value = 0;
    pc.in.reserve_pump_current_ma.quality = IRR_QUALITY_VALID;

    pc.in.main_pump_failed = ps.fault_pump;
    pc.in.reserve_pump_failed = false;
    pc.in.reserve_pump_installed = true;

    pc.in.valve_open_feedback = pc.out.valve_open;
    pc.in.vc_open = false;

    pc.in.enclosure_wet = false;

    /* Flow pulses accrue only while actually delivering (one per beat). */
    if (delivering) {
        pc.flow_pulses++;
    }
    pc.in.flow_pulses = pc.flow_pulses;
    pc.in.flow_sensor_ok = !ps.fault_water_meter;

    pc.in.isolation_available = true;
    pc.in.isolation_verified = true;
    pc.in.standalone_mode = false;

    pc.in.now_us = now_us;
}

/**
 * @brief Fill the WC topology snapshot from the discovered network.
 */
bool Rs485Network::snapshot(irr_wc_topology_t *out) const
{
    if (out == nullptr) {
        return false;
    }
    std::memset(out, 0, sizeof(*out));
    out->configured = ran_;
    out->wc_fault_rs485 = wc_fault_rs485_ || transportFault() != IRR_MASTER_TX_OK;
    out->wc_fault_config_flash = wc_fault_config_flash_;
    out->wc_fault_oled = wc_fault_oled_;
    out->wc_fault_buzzer = wc_fault_buzzer_;
    out->crc_errors = crc_errors_;
    out->retries = retries_;
    out->last_valid_response_age_us = last_valid_response_age_us_;
    if (!ran_) {
        return true;
    }

    /* PCs: all discovered bus nodes. */
    uint8_t pi = 0;
    for (const PcNode &pc : pcs_) {
        if (pi >= IRR_WC_MAX_PCS) {
            break;
        }
        irr_wc_pc_t *dst = &out->pcs[pi];
        dst->id = (uint8_t)pc.pc_id;
        std::snprintf(dst->serial, sizeof(dst->serial), "PC-%04u",
                      (unsigned)pc.serial);
        dst->serial[15] = '\0';
        dst->online = pc.present && pc.address != 0 && !pc.fault_rs485;
        dst->address = pc.address;
        dst->fault_leak = pc.fault_leak;
        dst->fault_config_storage = pc.fault_config_storage;
        dst->fault_pump = pc.fault_pump;
        dst->fault_valve = pc.fault_valve;
        dst->fault_water_meter = pc.fault_water_meter;
        dst->fault_rs485 = pc.fault_rs485;
        dst->fault_flow = pc.fault_flow;
        dst->fault_pressure_diff = pc.fault_pressure_diff;
        dst->flow_ml_min = pc.flow_ml_min;
        dst->flow_valid = !pc.fault_flow && !pc.fault_water_meter;
        dst->delivered_ml = pc.delivered_ml;
        dst->pressure_in_pa = (int32_t)pc.pressure1_pa;
        dst->pressure_out_pa = (int32_t)pc.pressure2_pa;
        dst->pressure_valid = !pc.fault_pump;
        dst->active_pump = pc.active_pump;
        dst->pump_cycles = pc.pump_cycles;
        dst->pump_runtime_s = pc.pump_runtime_s;
        pi++;
    }
    out->pc_count = pi;

    /* Zones: the first PC's four lines (backward-compatible /config/zones). */
    out->line_count = IRR_WC_MAX_LINES;
    for (uint8_t li = 0; li < IRR_WC_MAX_LINES; li++) {
        out->lines[li].id = (uint8_t)(li + 1);
        out->lines[li].network_type = line_network_type_[li];
        uint8_t vi = 0;
        for (const VcNode &vc : vcs_) {
            if (vc.pc_id != 1 || vc.line_id != (int)(li + 1)) {
                continue;
            }
            if (vi >= IRR_WC_MAX_VCS_PER_LINE) {
                break;
            }
            irr_wc_vc_t *dst = &out->lines[li].vcs[vi];
            dst->id = (uint8_t)vc.vc_id;
            std::snprintf(dst->serial, sizeof(dst->serial), "VC-%04u",
                          (unsigned)vc.serial);
            dst->serial[15] = '\0';
            dst->online = vc.present && vc.address != 0;
            dst->open = vc.out.valve_open;
            dst->address = vc.address;
            dst->light_lux = vc.light_lux;
            dst->temp_mc = vc.temp_mc;
            dst->moisture_pct = vc.moisture_pct;
            /* Fixed VC hardware has no pressure sensor; hydraulic truth is model-only. */
            dst->pressure_pa = 0;
            dst->light_valid = vc.light_valid;
            dst->temp_valid = vc.temp_valid;
            dst->moisture_valid = vc.moisture_valid;
            dst->pressure_valid = false;
            dst->fault_valve = vc.fault_valve;
            dst->fault_pressure_sensor = false;
            dst->fault_temp_sensor = vc.fault_temp_sensor;
            dst->fault_light_sensor = vc.fault_light_sensor;
            dst->fault_moisture_sensor = vc.fault_moisture_sensor;
            dst->fault_moisture_timeout = vc.fault_moisture_timeout;
            vi++;
        }
        out->lines[li].vc_count = vi;
    }

    /* Flat all-PC VC list for the aggregate /network view. */
    uint8_t ni = 0;
    for (const VcNode &vc : vcs_) {
        if (ni >= IRR_WC_MAX_VCS) {
            break;
        }
        irr_wc_net_vc_t *dst = &out->net_vcs[ni];
        dst->id = (uint8_t)vc.vc_id;
        dst->pc_id = (uint8_t)vc.pc_id;
        dst->line_id = (uint8_t)vc.line_id;
        std::snprintf(dst->serial, sizeof(dst->serial), "VC-%04u",
                      (unsigned)vc.serial);
        dst->serial[15] = '\0';
        dst->online = vc.present && vc.address != 0;
        dst->open = vc.out.valve_open;
        dst->address = vc.address;
        dst->light_lux = vc.light_lux;
        dst->temp_mc = vc.temp_mc;
        dst->moisture_pct = vc.moisture_pct;
        /* Match the zone view: never project model pressure as installed telemetry. */
        dst->pressure_pa = 0;
        dst->light_valid = vc.light_valid;
        dst->temp_valid = vc.temp_valid;
        dst->moisture_valid = vc.moisture_valid;
        dst->pressure_valid = false;
        dst->fault_valve = vc.fault_valve;
        dst->fault_pressure_sensor = false;
        dst->fault_temp_sensor = vc.fault_temp_sensor;
        dst->fault_light_sensor = vc.fault_light_sensor;
        dst->fault_moisture_sensor = vc.fault_moisture_sensor;
        dst->fault_moisture_timeout = vc.fault_moisture_timeout;
        ni++;
    }
    out->net_vc_count = ni;

    return true;
}

/**
 * @brief Set a VC's driver-fault injection.
 */
bool Rs485Network::setVcDriverFaults(uint32_t serial, const DriverFaults &faults)
{
    VcNode *vc = findBySerial(serial);
    if (vc == nullptr) {
        return false;
    }
    vc->faults = faults;
    return true;
}

/**
 * @brief Set a PC's driver-fault injection.
 */
bool Rs485Network::setPcDriverFaults(uint32_t serial, const DriverFaults &faults)
{
    PcNode *pc = findPcBySerial(serial);
    if (pc == nullptr) {
        return false;
    }
    pc->faults = faults;
    return true;
}

/**
 * @brief Reset accumulated statistics.
 */
void Rs485Network::resetStats(bool reset_pumps, bool reset_diagnostics)
{
    if (reset_pumps) {
        for (PcNode &pc : pcs_) {
            pc.pump_cycles = 0;
            pc.pump_runtime_s = 0;
        }
    }
    if (reset_diagnostics) {
        crc_errors_ = 0;
        retries_ = 0;
        last_valid_response_us_ = -1;
        last_valid_response_age_us_ = -1;
    }
}

/**
 * @brief Mark a VC's moisture delivery as timed out (D11).
 */
void Rs485Network::setMoistureTimeout(uint32_t serial)
{
    VcNode *vc = findBySerial(serial);
    if (vc != nullptr) {
        vc->fault_moisture_timeout = true;
    }
}

/**
 * @brief Clear a VC's moisture-delivery timeout flag.
 */
void Rs485Network::clearMoistureTimeout(uint32_t serial)
{
    VcNode *vc = findBySerial(serial);
    if (vc != nullptr) {
        vc->fault_moisture_timeout = false;
    }
}

/** @brief Find a VC node by numeric serial. */
Rs485Network::VcNode *Rs485Network::findBySerial(uint32_t serial)
{
    for (VcNode &vc : vcs_) {
        if (vc.serial == serial) {
            return &vc;
        }
    }
    return nullptr;
}

/** @brief Find a PC node by raw or role-qualified numeric serial. */
Rs485Network::PcNode *Rs485Network::findPcBySerial(uint32_t serial)
{
    for (PcNode &pc : pcs_) {
        /* The WC side role-qualifies PC serials (| 0x80000000); match either
         * the raw serial or its role-qualified form. */
        if (pc.serial == serial || (pc.serial | 0x80000000u) == serial) {
            return &pc;
        }
    }
    return nullptr;
}

/** @brief Find a PC's topology state by PC id. */
const PcState *Rs485Network::findPcState(const SimTopology &topo,
                                         int pc_id) const
{
    for (const PcState &pc : topo.pcs) {
        if (pc.id == pc_id) {
            return &pc;
        }
    }
    return nullptr;
}

/** @brief Find a VC's topology state by PC/line/VC id. */
const VcState *Rs485Network::findVcState(const SimTopology &topo, int pc_id,
                                         int line_id, int vc_id) const
{
    for (const PcState &pc : topo.pcs) {
        if (pc.id != pc_id) {
            continue;
        }
        for (const LineState &line : pc.lines) {
            if (line.id != line_id) {
                continue;
            }
            for (const VcState &vs : line.vcs) {
                if (vs.id == vc_id) {
                    return &vs;
                }
            }
        }
    }
    return nullptr;
}

} /* namespace irr */
