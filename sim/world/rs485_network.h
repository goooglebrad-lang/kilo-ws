#ifndef IRR_SIM_WORLD_RS485_NETWORK_H
#define IRR_SIM_WORLD_RS485_NETWORK_H

/*
 * Host-only RS-485 network (S29): the WC master plus one *real* `irr_vc_t`
 * controller core per simulator VC, all on a shared `irr_bus_t`. This replaces
 * the S28 direct projection: the WC learns the device inventory by running the
 * discovery search over the bus (HELLO → serial + role → address assignment),
 * and commands the VCs (OPEN/CLOSE) through link frames over the same bus. The
 * sim feeds each core its peripheral inputs (sensors/feedback/coil/supply) from
 * the topology's `VcState` and reads the core's valve output back.
 *
 * PCs are modeled as discoverable bus nodes (role=PC, serial, online, address)
 * but do not run a controller core on the bus; their pump/valve behavior stays
 * in the hydraulic sim (`PcState`). Address assignment is sequential across the
 * whole bus, with the role carried in the `HELLO_ACK` and reported separately
 * (D5 fallback): this keeps the discovery primitive unchanged and avoids
 * role-range regressions.
 *
 * The simulator's `g_topo` remains the source of truth for *physical* topology
 * (which VC exists and on which line); `resync` mirrors it into bus nodes, but
 * the snapshot the WC reads is derived only from the discovery result.
 */

#include <cstdint>
#include <vector>

#include "controllers/wc/api/wc_api.h"
#include "sim/world/topology.h"

extern "C" {
#include "controllers/pc/pc_controller.h"
#include "controllers/pc/pc_node.h"
#include "controllers/vc/vc_controller.h"
#include "controllers/vc/vc_node.h"
#include "shared/comm/bus_byte_link.h"
#include "shared/comm/master_runtime.h"
#include "shared/comm/message.h"
#include "shared/comm/node_runtime.h"
#include "shared/comm/transport.h"
}

namespace irr {

/* Low-level driver effects (rs485 Phase D, plan §4.1.1). Disabled by default.
 * The faults are per bus node and are applied by the host harness, never in
 * firmware. */
struct DriverFaults {
    bool overrun = false;              /* RX ring overrun: one frame error, then resync */
    uint16_t de_turnaround_ticks = 0;  /* delay between request and DE turn-on */
    uint16_t adc_latency_ticks = 0;    /* sensor value delayed by N beats (stale) */
    bool teardrop = false;             /* response frame aborted on its last byte */
};

class Rs485Network {
public:
    /* Rebuild the bus + VC cores to match `topo` and run discovery. */
    void resync(const SimTopology &topo);

    /* Feed each VC core its peripheral inputs and advance it one step. */
    void step(const SimTopology &topo, int64_t now_us);

    /* WC -> VC commands over the bus. Returns true when the valve changed. */
    bool applyOpen(uint32_t serial, int64_t now_us);
    bool applyClose(uint32_t serial, int64_t now_us);

    /* WC -> PC delivery commands over the bus (full dose integration). */
    bool applyPcStart(uint32_t serial, uint8_t valve_index, uint64_t volume_ul,
                      int64_t deadline_us, int64_t permit_us, int64_t now_us,
                      uint64_t operation_id);
    bool applyPcStop(uint32_t serial, uint64_t operation_id, int64_t now_us);
    bool applyPcRenew(uint32_t serial, uint64_t operation_id,
                      uint32_t renewal_seq, uint32_t permit_ms,
                      int64_t now_us);

    /* Read the PC's LEVEL sensor over the wire (TELEMETRY). Returns false when
     * the node is absent, the reading is invalid, or the exchange failed. */
    bool readPcLevel(uint32_t serial, int64_t now_us, int64_t *level_ml);

    /* Read the PC core's delivery state for the coordinator feedback loop.
     * Returns false unless the core is bound to `operation_id`, so stale or
     * unidentified state cannot advance a newer operation. The dose is usable
     * only when dose_validity is IRR_VALIDITY_VALID. */
    bool pcFeedback(uint32_t serial, uint64_t operation_id, bool *terminal,
                    bool *fault, bool *dose_complete, uint64_t *dose_ul,
                    irr_validity_t *dose_validity);

    /* Read a VC's observed soil moisture (percent) over the wire (TELEMETRY). */
    bool vcMoisturePct(uint32_t serial, int64_t now_us, int64_t *pct);
    /* Local simulated acquisition time, not the remote reply timestamp. */
    bool vcMoistureTelemetry(uint32_t serial, int64_t now_us, irr_telemetry_t *out);

    /* Fill the WC topology snapshot from the discovered network. */
    bool snapshot(irr_wc_topology_t *out) const;

    /* Reset pump runtime/cycles (reset_pumps) and/or exchange statistics
     * (reset_diagnostics). */
    void resetStats(bool reset_pumps, bool reset_diagnostics);

    /* Driver-fault injection (host harness). Returns false for an unknown
     * serial. Safe to call without a resync. */
    bool setVcDriverFaults(uint32_t serial, const DriverFaults &faults);
    bool setPcDriverFaults(uint32_t serial, const DriverFaults &faults);

    /* Mark a VC's moisture delivery as timed out (D11). */
    void setMoistureTimeout(uint32_t serial);
    void clearMoistureTimeout(uint32_t serial);

    bool configured() const { return ran_; }

private:
    struct PcNode {
        uint32_t serial = 0;
        int pc_id = 0;
        uint8_t address = 0;
        bool present = false;
        bool fault_rs485 = false;
        bool fault_leak = false;
        bool fault_config_storage = false;
        bool fault_pump = false;
        bool fault_valve = false;
        bool fault_water_meter = false;
        bool fault_flow = false;
        bool fault_pressure_diff = false;
        DriverFaults faults;
        uint8_t active_pump = 0;   /* 0 auto, 1 main, 2 reserve */
        uint32_t pump_cycles = 0;
        uint32_t pump_runtime_s = 0;
        int64_t delivered_ml = 0;
        int64_t pressure1_pa = 0;
        int64_t pressure2_pa = 0;
        int32_t flow_ml_min = 0;
        bool pump_was_on = false;

        irr_pc_t core{};
        irr_pc_inputs_t in{};
        irr_pc_outputs_t out{};
        uint64_t flow_pulses = 0;

        irr_node_t node{};
        irr_byte_link_t link{};
        irr_bus_byte_link_ctx_t link_ctx{};
        irr_pc_node_ctx_t node_ctx{};
    };

    struct VcNode {
        uint32_t serial = 0;
        int pc_id = 0;
        int line_id = 0;
        int vc_id = 0;
        uint8_t address = 0;
        bool present = false;
        int64_t light_lux = 0;
        int64_t temp_mc = 0;
        int64_t moisture_pct = 0;
        int64_t pressure_pa = 0;
        bool light_valid = false;
        bool temp_valid = false;
        bool moisture_valid = false;
        bool moisture_captured = false;
        int64_t moisture_capture_us = 0;
        bool pressure_valid = false;
        bool fault_valve = false;
        bool fault_pressure_sensor = false;
        bool fault_temp_sensor = false;
        bool fault_light_sensor = false;
        bool fault_moisture_sensor = false;
        bool fault_moisture_timeout = false;
        DriverFaults faults;
        static constexpr size_t kAdcRing = 16;
        int64_t adc_moisture[kAdcRing] = {};
        size_t adc_pos = 0;
        size_t adc_count = 0;
        irr_vc_t core{};
        irr_vc_inputs_t in{};
        irr_vc_outputs_t out{};

        irr_node_t node{};
        irr_byte_link_t link{};
        irr_bus_byte_link_ctx_t link_ctx{};
        irr_vc_node_ctx_t node_ctx{};
    };

    uint8_t line_network_type_[IRR_WC_MAX_LINES] = {
        IRR_WC_NET_PYRAMID, IRR_WC_NET_PYRAMID,
        IRR_WC_NET_PYRAMID, IRR_WC_NET_PYRAMID};

    void runDiscovery();
    void buildInputs(VcNode &vc, const VcState &vs, int64_t now_us);
    void advance(VcNode &vc, int64_t now_us);
    void copySensors(VcNode &vc, const VcState &vs);
    bool sendCommand(VcNode &vc, irr_msg_type_t type, int64_t now_us);
    void buildPcInputs(PcNode &pc, const PcState &ps, int64_t now_us);
    bool sendPcCommand(PcNode &pc, const irr_msg_t &msg, int64_t now_us);
    bool readTelemetry(VcNode &vc, int64_t now_us, irr_msg_telemetry_t *out);
    VcNode *findBySerial(uint32_t serial);
    PcNode *findPcBySerial(uint32_t serial);
    const VcState *findVcState(const SimTopology &topo, int pc_id, int line_id,
                               int vc_id) const;
    const PcState *findPcState(const SimTopology &topo, int pc_id) const;

    irr_bus_t bus_{};
    irr_master_t master_{};
    irr_byte_link_t master_link_{};
    irr_bus_byte_link_ctx_t master_link_ctx_{};
    std::vector<PcNode> pcs_;
    std::vector<VcNode> vcs_;
    bool wc_fault_rs485_ = false;
    bool wc_fault_config_flash_ = false;
    bool wc_fault_oled_ = false;
    bool wc_fault_buzzer_ = false;
    bool ran_ = false;

    /* Exchange statistics (system.md §5), accumulated by the sim RS-485 model. */
    uint32_t crc_errors_ = 0;
    uint32_t retries_ = 0;
    int64_t last_valid_response_us_ = 0;
    int64_t last_valid_response_age_us_ = -1;
    int64_t last_step_us_ = 0;

    static constexpr int64_t kLeaseUs = 60000000; /* 60 s VC valve lease */
};

} /* namespace irr */

#endif /* IRR_SIM_WORLD_RS485_NETWORK_H */
