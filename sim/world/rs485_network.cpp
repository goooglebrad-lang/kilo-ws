#include "sim/world/rs485_network.h"

#include <cstdio>
#include <cstring>

#include "shared/comm/discovery.h"
#include "shared/comm/link.h"

namespace irr {

namespace {

/* Parse "VC-%04d" into a uint32_t serial (0 when it does not match). */
uint32_t serial_from_string(const char *s)
{
    unsigned int v = 0;
    if (std::sscanf(s, "VC-%u", &v) != 1) {
        return 0;
    }
    return (uint32_t)v;
}

/* Parse "PC-%04d" into a uint32_t serial (0 when it does not match). */
uint32_t pc_serial_from_string(const char *s)
{
    unsigned int v = 0;
    if (std::sscanf(s, "PC-%u", &v) != 1) {
        return 0;
    }
    return (uint32_t)v;
}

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

void Rs485Network::resync(const SimTopology &topo)
{
    pcs_.clear();
    vcs_.clear();
    ran_ = false;
    wc_fault_rs485_ = topo.wc.fault_rs485;
    std::memset(&bus_, 0, sizeof(bus_));
    irr_bus_init(&bus_);
    (void)irr_bus_add_node(&bus_, IRR_LINK_ADDR_MASTER);

    if (topo.pcs.empty()) {
        return;
    }

    /* Every PC is a discoverable bus node (role=PC). */
    for (const PcState &pc : topo.pcs) {
        PcNode node;
        node.serial = pc_serial_from_string(pc.serial);
        node.pc_id = pc.id;
        node.fault_rs485 = pc.fault_rs485;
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
    for (PcNode &pc : pcs_) {
        if (pc.address == 0) {
            pc.present = false;
            continue;
        }
        (void)irr_bus_add_node(&bus_, pc.address);
        irr_pc_config_t pcfg;
        irr_pc_config_default(&pcfg);
        irr_pc_init(&pc.core, &pcfg);
        irr_pc_reset(&pc.core, 0);
        pc.node_ctx.core = &pc.core;
        pc.node_ctx.serial = pc.serial;
        irr_bus_byte_link_init(&pc.link, &pc.link_ctx, &bus_, pc.address);
        irr_node_init(&pc.node, &pc.link, pc.address, irr_pc_node_apply,
                      &pc.node_ctx);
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
}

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

void Rs485Network::step(const SimTopology &topo, int64_t now_us)
{
    if (!ran_) {
        return;
    }
    for (VcNode &vc : vcs_) {
        const VcState *vs = findVcState(topo, vc.pc_id, vc.line_id, vc.vc_id);
        if (vs == nullptr) {
            continue;
        }
        copySensors(vc, *vs);
        buildInputs(vc, *vs, now_us);
        irr_vc_step(&vc.core, &vc.in, &vc.out);
    }
    for (PcNode &pc : pcs_) {
        const PcState *ps = findPcState(topo, pc.pc_id);
        if (ps == nullptr || !pc.present || pc.address == 0) {
            continue;
        }
        buildPcInputs(pc, *ps, now_us);
        irr_pc_step(&pc.core, &pc.in, &pc.out);
    }
}

void Rs485Network::copySensors(VcNode &vc, const VcState &vs)
{
    vc.light_lux = vs.light_lux;
    vc.temp_mc = vs.temp_mc;
    vc.moisture_pct = vs.moisture_pct;
    vc.pressure_pa = vs.pressure_pa;
    vc.light_valid = !vs.fault_light_sensor;
    vc.temp_valid = !vs.fault_temp_sensor;
    vc.moisture_valid = true;
    vc.pressure_valid = vs.pressure_valid;

    /* Mirror the reading into the node context so TELEMETRY responses carry
     * the live soil-moisture value. */
    vc.node_ctx.moisture_pct = vc.moisture_pct;
    vc.node_ctx.moisture_valid = vc.moisture_valid;
}

void Rs485Network::buildInputs(VcNode &vc, const VcState &vs, int64_t now_us)
{
    std::memset(&vc.in, 0, sizeof(vc.in));
    const bool energized = (vc.core.state == IRR_VC_STATE_OPENING ||
                            vc.core.state == IRR_VC_STATE_OPEN);
    vc.in.feedback_supported = true;
    vc.in.open_feedback = energized;
    vc.in.closed_feedback = !energized;

    const bool valid = !vs.fault_valve;
    vc.in.coil_current_ma.value = valid ? 200 : 0;
    vc.in.coil_current_ma.scale = 0;
    vc.in.coil_current_ma.quality = valid ? IRR_QUALITY_VALID : IRR_QUALITY_INVALID;
    vc.in.coil_current_ma.timestamp_us = now_us;
    vc.in.coil_ok = valid;

    vc.in.supply_mv.value = 5000;
    vc.in.supply_mv.scale = 0;
    vc.in.supply_mv.quality = IRR_QUALITY_VALID;
    vc.in.supply_mv.timestamp_us = now_us;
    vc.in.supply_ok = true;

    vc.in.now_us = now_us;
}

void Rs485Network::advance(VcNode &vc, int64_t now_us)
{
    const bool energized = (vc.core.state == IRR_VC_STATE_OPENING ||
                            vc.core.state == IRR_VC_STATE_OPEN);
    std::memset(&vc.in, 0, sizeof(vc.in));
    vc.in.feedback_supported = true;
    vc.in.open_feedback = energized;
    vc.in.closed_feedback = !energized;
    vc.in.coil_current_ma.value = 200;
    vc.in.coil_current_ma.quality = IRR_QUALITY_VALID;
    vc.in.coil_current_ma.timestamp_us = now_us;
    vc.in.coil_ok = true;
    vc.in.supply_mv.value = 5000;
    vc.in.supply_mv.quality = IRR_QUALITY_VALID;
    vc.in.supply_mv.timestamp_us = now_us;
    vc.in.supply_ok = true;
    vc.in.now_us = now_us;
    irr_vc_step(&vc.core, &vc.in, &vc.out);
}

bool Rs485Network::sendCommand(VcNode &vc, irr_msg_type_t type, int64_t now_us)
{
    /* Inter-frame idle gap so listeners reset their RX buffers (and the node's
     * stream parser re-synchronizes) before the new frame. */
    for (int i = 0; i < 2 && irr_bus_idle(&bus_); i++) {
        irr_bus_step(&bus_);
    }

    if (!irr_master_send(&master_, vc.address, type)) {
        return false;
    }

    /* Drive the wire and the target node until it dispatches the command. */
    uint32_t before = vc.node.rx_frames;
    for (int i = 0; i < 100 && vc.node.rx_frames == before; i++) {
        irr_bus_step(&bus_);
        irr_node_tick(&vc.node, now_us);
    }
    return vc.node.rx_frames > before;
}

bool Rs485Network::applyOpen(uint32_t serial, int64_t now_us)
{
    VcNode *vc = findBySerial(serial);
    if (vc == nullptr || vc->address == 0) {
        return false;
    }
    if (!sendCommand(*vc, IRR_MSG_OPEN, now_us)) {
        return false;
    }
    advance(*vc, now_us);
    return vc->out.valve_open;
}

bool Rs485Network::applyClose(uint32_t serial, int64_t now_us)
{
    VcNode *vc = findBySerial(serial);
    if (vc == nullptr || vc->address == 0) {
        return false;
    }
    if (!sendCommand(*vc, IRR_MSG_CLOSE, now_us)) {
        return false;
    }
    advance(*vc, now_us);
    return !vc->out.valve_open;
}

bool Rs485Network::sendPcCommand(PcNode &pc, const irr_msg_t &msg,
                                 int64_t now_us)
{
    for (int i = 0; i < 2 && irr_bus_idle(&bus_); i++) {
        irr_bus_step(&bus_);
    }
    if (!irr_master_send_msg(&master_, pc.address, &msg)) {
        return false;
    }
    uint32_t before = pc.node.rx_frames;
    for (int i = 0; i < 100 && pc.node.rx_frames == before; i++) {
        irr_bus_step(&bus_);
        irr_node_tick(&pc.node, now_us);
    }
    return pc.node.rx_frames > before;
}

bool Rs485Network::applyPcStart(uint32_t serial, uint8_t valve_index,
                                uint64_t volume_ul, int64_t deadline_us,
                                int64_t permit_us, int64_t now_us)
{
    PcNode *pc = findPcBySerial(serial);
    if (pc == nullptr || pc->address == 0) {
        return false;
    }
    irr_msg_t m;
    std::memset(&m, 0, sizeof(m));
    m.type = IRR_MSG_PC_START;
    m.u.pc_start.valve_index = valve_index;
    m.u.pc_start.volume_ul = volume_ul;
    m.u.pc_start.deadline_us = deadline_us;
    m.u.pc_start.permit_us = permit_us;
    return sendPcCommand(*pc, m, now_us);
}

bool Rs485Network::applyPcStop(uint32_t serial, int64_t now_us)
{
    PcNode *pc = findPcBySerial(serial);
    if (pc == nullptr || pc->address == 0) {
        return false;
    }
    irr_msg_t m;
    std::memset(&m, 0, sizeof(m));
    m.type = IRR_MSG_PC_STOP;
    return sendPcCommand(*pc, m, now_us);
}

bool Rs485Network::applyPcRenew(uint32_t serial, int64_t permit_us,
                                int64_t now_us)
{
    PcNode *pc = findPcBySerial(serial);
    if (pc == nullptr || pc->address == 0) {
        return false;
    }
    irr_msg_t m;
    std::memset(&m, 0, sizeof(m));
    m.type = IRR_MSG_PC_RENEW;
    m.u.pc_renew.permit_us = permit_us;
    return sendPcCommand(*pc, m, now_us);
}

bool Rs485Network::pcFeedback(uint32_t serial, bool *terminal,
                              bool *dose_complete, uint64_t *dose_ul)
{
    PcNode *pc = findPcBySerial(serial);
    if (pc == nullptr) {
        return false;
    }
    if (terminal != nullptr) {
        *terminal = (pc->out.state == IRR_PC_STATE_STOPPED ||
                     pc->out.state == IRR_PC_STATE_FAULT);
    }
    if (dose_complete != nullptr) {
        *dose_complete = pc->out.dose_complete;
    }
    if (dose_ul != nullptr) {
        *dose_ul = pc->out.dose_ul;
    }
    return true;
}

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

bool Rs485Network::readTelemetry(VcNode &vc, int64_t now_us,
                                 irr_msg_telemetry_t *out)
{
    for (int i = 0; i < 2 && irr_bus_idle(&bus_); i++) {
        irr_bus_step(&bus_);
    }
    if (!irr_master_send(&master_, vc.address, IRR_MSG_TELEMETRY)) {
        return false;
    }
    for (int i = 0; i < 200; i++) {
        irr_bus_step(&bus_);
        irr_node_tick(&vc.node, now_us);
        irr_msg_t m;
        if (irr_master_receive(&master_, &m) &&
            m.type == IRR_MSG_TELEMETRY) {
            if (out != nullptr) {
                *out = m.u.telemetry;
            }
            return true;
        }
    }
    return false;
}

void Rs485Network::buildPcInputs(PcNode &pc, const PcState &ps, int64_t now_us)
{
    std::memset(&pc.in, 0, sizeof(pc.in));
    const bool pumping = pc.out.pump_on;
    const bool delivering = pc.out.pump_on && pc.out.valve_open;

    /* Pressure follows the pump; flow is present only while metering. */
    int64_t pressure = pumping ? ps.pressure_setpoint_pa : 0;
    pc.in.pressure_in_pa.value = pressure;
    pc.in.pressure_in_pa.quality = IRR_QUALITY_VALID;
    pc.in.pressure_out_pa.value = pressure;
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

bool Rs485Network::snapshot(irr_wc_topology_t *out) const
{
    if (out == nullptr) {
        return false;
    }
    std::memset(out, 0, sizeof(*out));
    out->configured = ran_;
    out->wc_fault_rs485 = wc_fault_rs485_;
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
        pi++;
    }
    out->pc_count = pi;

    /* Zones: the first PC's four lines (backward-compatible /config/zones). */
    out->line_count = IRR_WC_MAX_LINES;
    for (uint8_t li = 0; li < IRR_WC_MAX_LINES; li++) {
        out->lines[li].id = (uint8_t)(li + 1);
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
            dst->pressure_pa = vc.pressure_pa;
            dst->light_valid = vc.light_valid;
            dst->temp_valid = vc.temp_valid;
            dst->moisture_valid = vc.moisture_valid;
            dst->pressure_valid = vc.pressure_valid;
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
        dst->pressure_pa = vc.pressure_pa;
        dst->light_valid = vc.light_valid;
        dst->temp_valid = vc.temp_valid;
        dst->moisture_valid = vc.moisture_valid;
        dst->pressure_valid = vc.pressure_valid;
        ni++;
    }
    out->net_vc_count = ni;

    return true;
}

Rs485Network::VcNode *Rs485Network::findBySerial(uint32_t serial)
{
    for (VcNode &vc : vcs_) {
        if (vc.serial == serial) {
            return &vc;
        }
    }
    return nullptr;
}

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
