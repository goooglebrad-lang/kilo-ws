#ifndef IRR_SIM_WORLD_TOPOLOGY_H
#define IRR_SIM_WORLD_TOPOLOGY_H

/*
 * Host-only configurable device topology for the simulator Web UI.
 *
 * A single mandatory WC, a bounded list of PCs (seeded with one), each with a
 * fixed set of four irrigation lines, each line holding 0..30 VCs. This is a
 * separate in-memory model from the mass-balance HydraulicSystem and the scoped
 * FaultInjector (which remain untouched for the legacy scenario/physics routes).
 *
 * Per-object faults are plain booleans here (not scope/id pairs): the simulator
 * UI toggles them directly and the pressure-propagation pass consumes them.
 */

#include <cstdint>
#include <vector>

namespace irr {

constexpr int kMaxPc = 4;        /* future-proof; seeded with 1 */
constexpr int kLinesPerPc = 4;   /* fixed */
constexpr int kMaxVcPerLine = 30;

struct WcState {
    char serial[16];
    bool irrigation_active;      /* (a) current irrigation status */
    int year, month, day;        /* (b) date/time settings */
    int hour, minute, second;
    int schedule_start_min;      /* (c) schedule parameters (minutes since midnight) */
    int schedule_duration_min;
    int64_t tank_water_ml;       /* (d) irrigation system parameters (water meter) */
    int64_t tank_capacity_ml;
    bool fault_rs485;            /* (e) peripheral failure simulation */
    bool fault_config_flash;
    bool fault_oled;
    bool fault_buzzer;
};

struct VcState {
    int id;                      /* 1..30 within its line */
    char serial[16];
    int address;                 /* RS-485 network address (editable) */
    int64_t light_lux;           /* (a) sensor readings */
    int64_t temp_mc;             /* milli-degrees C */
    int64_t moisture_pct;        /* 0..100 */
    int64_t pressure_pa;         /* (d) measured pressure (derived, read-only) */
    bool pressure_valid;
    bool fault_valve;            /* (b) valve failure */
    bool fault_pressure_sensor;  /* (c) pressure sensor failure */
    bool fault_temp_sensor;
    bool fault_light_sensor;
};

struct LineState {
    int id;                      /* 1..4 */
    bool valve_open;
    bool fault_break;            /* hydraulic line break */
    std::vector<VcState> vcs;    /* 0..30 */
};

struct PcState {
    int id;                      /* 1..kMaxPc */
    char serial[16];
    int address;                 /* RS-485 network address (editable) */
    bool pump_on;
    int64_t pressure_setpoint_pa; /* pump output pressure */
    bool fault_leak;             /* leak simulation */
    bool fault_config_storage;
    bool fault_pump;
    bool fault_valve;            /* PC-side valve failure */
    bool fault_water_meter;
    bool fault_rs485;
    std::vector<LineState> lines; /* always 4 */
};

struct SimTopology {
    WcState wc;
    std::vector<PcState> pcs;
    bool physical_sim_enabled;   /* master toggle for the hydraulic environment */
};

/* Seeded topology: WC + 1 PC + 4 lines (2/1/1/0 VCs), physical sim on. */
SimTopology makeDefaultTopology();

LineState *findLine(SimTopology &topo, int pcId, int lineId);
VcState *findVc(SimTopology &topo, int pcId, int lineId, int vcId);

/* Append a VC with the next contiguous id and a globally-unique serial
 * (VC-%04d); null if the line is full. */
VcState *addVc(SimTopology &topo, LineState &line);

/* Remove a VC by 1-based id and renumber the remainder to 1..n. */
bool removeVc(LineState &line, int vcId);

/* Next unique VC serial suffix (VC-%04d): max existing numeric suffix + 1,
 * minimum 1. Never reuses a live serial (removals leave gaps). */
int nextVcSerial(const SimTopology &topo);

/* Next free RS-485 address: max(2, highest assigned PC/VC address) + 1. */
int nextNodeAddress(const SimTopology &topo);

} /* namespace irr */

#endif /* IRR_SIM_WORLD_TOPOLOGY_H */
