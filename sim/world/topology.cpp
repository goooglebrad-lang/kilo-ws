/**
 * @file topology.cpp
 * @brief Implementation of the simulator topology helpers (see topology.h).
 * @req SIM-T-008
 */

#include "sim/world/topology.h"

#include <cstdio>
#include <cstring>

namespace irr {

namespace {

/** @brief Copy at most 15 characters into a fixed 16-byte serial, NUL-terminated. */
void set_serial(char dst[16], const char *src)
{
    std::strncpy(dst, src, 15);
    dst[15] = '\0';
}

} /* namespace */

/**
 * @brief Build the seeded topology.
 */
SimTopology makeDefaultTopology()
{
    SimTopology topo{};
    topo.physical_sim_enabled = true;

    set_serial(topo.wc.serial, "WC-0001");
    topo.wc.irrigation_active = false;
    topo.wc.year = 2026;
    topo.wc.month = 10;
    topo.wc.day = 25;
    topo.wc.hour = 9;
    topo.wc.minute = 0;
    topo.wc.second = 0;
    topo.wc.schedule_start_min = 0;
    topo.wc.schedule_duration_min = 0;
    topo.wc.tank_water_ml = 50000;
    topo.wc.tank_capacity_ml = 50000;

    PcState pc{};
    pc.id = 1;
    set_serial(pc.serial, "PC-0001");
    pc.address = 2;
    pc.pump_on = false;
    pc.pressure_setpoint_pa = 200000;

    const int vcs_per_line[kLinesPerPc] = {2, 1, 1, 0};
    int vc_serial = 1;
    for (int li = 0; li < kLinesPerPc; li++) {
        LineState line{};
        line.id = li + 1;
        line.valve_open = false;
        line.fault_break = false;
        for (int vi = 0; vi < vcs_per_line[li]; vi++) {
            VcState vc{};
            vc.id = vi + 1;
            char serial[16];
            snprintf(serial, sizeof(serial), "VC-%04d", vc_serial);
            set_serial(vc.serial, serial);
            vc.address = 2 + vc_serial; /* master=1, PC=2, VCs 3.. */
            vc_serial++;
            vc.light_lux = 0;
            vc.temp_mc = 22000;
            vc.moisture_pct = 30;
            vc.pressure_pa = 0;
            vc.pressure_valid = true;
            line.vcs.push_back(vc);
        }
        pc.lines.push_back(line);
    }

    topo.pcs.push_back(pc);
    return topo;
}

/**
 * @brief Find a line by PC id and line id.
 */
LineState *findLine(SimTopology &topo, int pcId, int lineId)
{
    for (PcState &pc : topo.pcs) {
        if (pc.id != pcId) {
            continue;
        }
        for (LineState &line : pc.lines) {
            if (line.id == lineId) {
                return &line;
            }
        }
        return nullptr;
    }
    return nullptr;
}

/**
 * @brief Find a VC by PC id, line id and VC id.
 */
VcState *findVc(SimTopology &topo, int pcId, int lineId, int vcId)
{
    LineState *line = findLine(topo, pcId, lineId);
    if (line == nullptr) {
        return nullptr;
    }
    for (VcState &vc : line->vcs) {
        if (vc.id == vcId) {
            return &vc;
        }
    }
    return nullptr;
}

/**
 * @brief Append a VC with the next contiguous id and a globally unique serial.
 */
VcState *addVc(SimTopology &topo, LineState &line)
{
    if ((int)line.vcs.size() >= kMaxVcPerLine) {
        return nullptr;
    }
    VcState vc{};
    vc.id = (int)line.vcs.size() + 1;
    char serial[16];
    snprintf(serial, sizeof(serial), "VC-%04d", nextVcSerial(topo));
    set_serial(vc.serial, serial);
    vc.address = nextNodeAddress(topo);
    vc.light_lux = 0;
    vc.temp_mc = 22000;
    vc.moisture_pct = 30;
    vc.pressure_pa = 0;
    vc.pressure_valid = true;
    line.vcs.push_back(vc);
    return &line.vcs.back();
}

/**
 * @brief Remove a VC by 1-based id and renumber the remainder.
 */
bool removeVc(LineState &line, int vcId)
{
    if (vcId < 1 || vcId > (int)line.vcs.size()) {
        return false;
    }
    line.vcs.erase(line.vcs.begin() + (vcId - 1));
    for (int i = 0; i < (int)line.vcs.size(); i++) {
        line.vcs[(size_t)i].id = i + 1;
    }
    return true;
}

/**
 * @brief Next unique VC serial suffix.
 */
int nextVcSerial(const SimTopology &topo)
{
    int max_suffix = 0;
    for (const PcState &pc : topo.pcs) {
        for (const LineState &line : pc.lines) {
            for (const VcState &vc : line.vcs) {
                int suffix = 0;
                if (std::sscanf(vc.serial, "VC-%d", &suffix) == 1 &&
                    suffix > max_suffix) {
                    max_suffix = suffix;
                }
            }
        }
    }
    return max_suffix + 1;
}

/**
 * @brief Next free RS-485 address.
 */
int nextNodeAddress(const SimTopology &topo)
{
    int max_addr = 2; /* master = 1, first PC = 2 */
    for (const PcState &pc : topo.pcs) {
        if (pc.address > max_addr) {
            max_addr = pc.address;
        }
        for (const LineState &line : pc.lines) {
            for (const VcState &vc : line.vcs) {
                if (vc.address > max_addr) {
                    max_addr = vc.address;
                }
            }
        }
    }
    return max_addr + 1;
}

} /* namespace irr */
