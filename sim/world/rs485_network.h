#ifndef IRR_SIM_WORLD_RS485_NETWORK_H
#define IRR_SIM_WORLD_RS485_NETWORK_H

/**
 * @file rs485_network.h
 * @brief Host-only RS-485 network (S29).
 *
 * @req SIM-T-007
 * @req FLT-T-003
 *
 * The WC master plus one *real* `irr_vc_t` controller core per simulator VC,
 * all on a shared `irr_bus_t`. This replaces the S28 direct projection: the WC
 * learns the device inventory by running the discovery search over the bus
 * (HELLO → serial + role → address assignment), and commands the VCs
 * (OPEN/CLOSE) through link frames over the same bus. The sim feeds each core
 * its peripheral inputs (sensors/feedback/coil/supply) from the topology's
 * `VcState` and reads the core's valve output back.
 *
 * PCs run controller cores behind discoverable bus nodes. Their actual actuator
 * outputs are distinct from the physical test controls in `PcState` and can be
 * observed through pcOutputs(). Address assignment is sequential across the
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

/**
 * @brief Low-level driver effects injected per bus node (rs485 Phase D).
 *
 * Disabled by default. The faults are applied by the host harness, never in
 * firmware.
 */
struct DriverFaults {
    bool overrun = false;              /**< RX ring overrun: one frame error, then resync. */
    uint16_t de_turnaround_ticks = 0;  /**< Delay between request and DE turn-on, ticks. */
    uint16_t adc_latency_ticks = 0;    /**< Sensor value delayed by N beats (stale). */
    bool teardrop = false;             /**< Response frame aborted on its last byte. */
};

/**
 * @brief Simulated RS-485 network binding the WC master to real VC/PC node
 *        cores.
 *
 * Discovery assigns bus addresses from the serials carried in HELLO_ACK;
 * commands and telemetry then travel over the simulated bus.
 */
class Rs485Network {
public:
    /* Synthetic host-model reset namespace, never a wire/hardware session. */
    static constexpr uint64_t kModelSessionDomain = UINT64_C(0x484f53544d4f444c);
    struct ModelSessionEvidence {
        uint32_t pc_serial = 0;
        uint64_t domain = kModelSessionDomain;
        uint64_t generation = 0;
        irr_time_us sampled_us = IRR_TIME_NEVER;
        bool qualified = false;
        bool bootstrap_zero = false;
        uint64_t flow_pulses = 0;
    };
    bool configureModelSessions(bool qualified, uint64_t generation,
                                irr_time_us quiet_us, irr_time_us max_age_us);
    bool pcModelSession(uint32_t serial, irr_time_us now_us,
                        ModelSessionEvidence *out);
    /**
     * @brief Rebuild the bus and controller cores to match @p topo, then run
     *        discovery.
     * @param topo  Physical topology to mirror into bus nodes.
     */
    void resync(const SimTopology &topo);

    /**
     * @brief Feed each core its peripheral inputs and advance it one step.
     * @param topo    Physical topology supplying sensor/fault inputs.
     * @param now_us  Current simulated time in microseconds.
     */
    void step(const SimTopology &topo, int64_t now_us);

    /**
     * @brief Send an OPEN command to a VC over the bus.
     * @param serial  VC serial (numeric form).
     * @param now_us  Current simulated time in microseconds.
     * @return        true only for a matched acceptance response, not physical proof.
     * @note Two-argument overload is for local simulation UI/tests only. It
     * allocates a monotonic intent and retains it across uncertain retries
     * until local CLOSE; control backends must supply their operation identity.
     */
    bool applyOpen(uint32_t serial, int64_t now_us);
    bool applyOpen(uint32_t serial, uint64_t operation_id, int64_t lease_us,
                   int64_t max_total_us, int64_t now_us);
    /** Retransmit the original OPEN payload, including after uncertain ACK loss. */
    bool applyOpen(uint32_t serial, uint64_t operation_id, int64_t now_us);
    bool applyRenew(uint32_t serial, uint64_t operation_id, uint32_t renewal_seq,
                    uint32_t permit_ms, int64_t now_us);
    bool applyClose(uint32_t serial, uint64_t operation_id, int64_t now_us);
    bool applyVcStopAll(uint32_t serial, int64_t now_us);
    bool readVcStatus(uint32_t serial, int64_t now_us, irr_msg_status_ack_t *out);
    /**
     * @brief Send a CLOSE command to a VC over the bus.
     * @param serial  VC serial (numeric form).
     * @param now_us  Current simulated time in microseconds.
     * @return        true only for a matched acceptance response, not physical proof.
     */
    bool applyClose(uint32_t serial, int64_t now_us);

    /**
     * @brief Send a PC START delivery command over the bus.
     * @param serial        PC serial (numeric form).
     * @param valve_index   Valve/line index for the delivery.
     * @param volume_ul     Target volume in microliters.
     * @param deadline_us   Absolute delivery deadline in microseconds.
     * @param permit_us     Absolute permit expiry in microseconds.
     * @param now_us        Current simulated time in microseconds.
     * @param operation_id  Operation identifier to bind the delivery to.
     * @return              true when the command exchange succeeded.
     */
    bool applyPcStart(uint32_t serial, uint8_t valve_index, uint64_t volume_ul,
                      int64_t deadline_us, int64_t permit_us, int64_t now_us,
                      uint64_t operation_id);
    /**
     * @brief Send a PC STOP command over the bus.
     * @param serial        PC serial (numeric form).
     * @param operation_id  Operation identifier to stop.
     * @param now_us        Current simulated time in microseconds.
     * @return              true when the command exchange succeeded.
     */
    bool applyPcStop(uint32_t serial, uint64_t operation_id, int64_t now_us);
    /**
     * @brief Send a PC RENEW (permit extension) command over the bus.
     * @param serial        PC serial (numeric form).
     * @param operation_id  Operation identifier to renew.
     * @param renewal_seq   Monotonic renewal sequence number.
     * @param permit_ms     Extended permit duration in milliseconds.
     * @param now_us        Current simulated time in microseconds.
     * @return              true when the command exchange succeeded.
     */
    bool applyPcRenew(uint32_t serial, uint64_t operation_id,
                      uint32_t renewal_seq, uint32_t permit_ms,
                      int64_t now_us);

    /**
     * @brief Read the PC's LEVEL sensor over the wire (TELEMETRY).
     * @param serial    PC serial (numeric form).
     * @param now_us    Current simulated time in microseconds.
     * @param level_ml  Optional destination for the level in milliliters.
     * @return          false when the node is absent, the reading is invalid, or
     *                  the exchange failed.
     */
    bool readPcLevel(uint32_t serial, int64_t now_us, int64_t *level_ml);
    /** Correlated wire observation only; contains no raw Hall/session proof. */
    bool readPcStatus(uint32_t serial, int64_t now_us, irr_msg_pc_status_ack_t *out);
    /** Latched transport failure, never physical-isolation/session evidence. */
    irr_master_tx_result_t transportFault() const {
        return master_.rx_contract_fault ? IRR_MASTER_TX_LINK_FAULT : transport_fault_;
    }

    /**
     * @brief Read the PC's correlated wire delivery state for the coordinator feedback
     *        loop.
     * @param serial          PC serial (numeric form).
     * @param operation_id    Operation that must be bound to the core.
     * @param terminal        Optional destination for the terminal-state flag.
     * @param fault           Optional destination for the fault flag.
     * @param dose_complete   Optional destination for the dose-complete flag.
     * @param dose_ul         Optional destination for the measured dose in
     *                        microliters.
     * @param dose_validity   Optional destination for the measured-dose validity.
     * @return                false unless a wire reply is bound to @p operation_id,
     *                        so stale state cannot advance a newer operation.
     *
     * @note The dose is usable only when @p dose_validity is
     *       IRR_VALIDITY_VALID.
     */
    bool pcFeedback(uint32_t serial, uint64_t operation_id, bool *terminal,
                    bool *fault, bool *dose_complete, uint64_t *dose_ul,
                    irr_validity_t *dose_validity);

    /** Live common-meter HOST-MODEL input, including after STOP; never the frozen
     * dose total. ModelSessionEvidence qualification is separate from PC_STATUS;
     * this method and pcOutputs never supply wire/session proof. */
    bool pcFlowCounter(uint32_t serial, uint64_t operation_id, uint64_t *pulses,
                       irr_time_us *sampled_us, irr_validity_t *validity);

    /** @brief Read actual simulated PC actuator outputs, not topology hints.
     * @note Read-only host-model observation, not wire telemetry or delivery ACK.
     */
    bool pcOutputs(uint32_t serial, irr_pc_outputs_t *out) const;

    /**
     * @brief Read a VC's observed soil moisture over the wire (TELEMETRY).
     * @param serial  VC serial (numeric form).
     * @param now_us  Current simulated time in microseconds.
     * @param pct     Optional destination for moisture in percent.
     * @return        true on a valid reading, false otherwise.
     */
    bool vcMoisturePct(uint32_t serial, int64_t now_us, int64_t *pct);
    /**
     * @brief Read a VC's moisture telemetry with a local acquisition timestamp.
     * @param serial  VC serial (numeric form).
     * @param now_us  Current simulated time in microseconds.
     * @param out     Destination telemetry.
     * @return        true on a valid reading, false otherwise.
     *
     * @note The timestamp is the local simulated acquisition time, not the
     *       remote reply timestamp.
     */
    bool vcMoistureTelemetry(uint32_t serial, int64_t now_us, irr_telemetry_t *out);

    /**
     * @brief Fill the WC topology snapshot from the discovered network.
     * @param out  Destination snapshot.
     * @return     true on success; false when @p out is null.
     *
     * @note The snapshot is derived only from the discovery result.
     */
    bool snapshot(irr_wc_topology_t *out) const;

    /**
     * @brief Reset accumulated statistics.
     * @param reset_pumps        Reset per-PC pump runtime/cycles.
     * @param reset_diagnostics  Reset exchange error/retry statistics.
     */
    void resetStats(bool reset_pumps, bool reset_diagnostics);

    /**
     * @brief Set a VC's driver-fault injection.
     * @param serial  VC serial (numeric form).
     * @param faults  Driver faults to apply.
     * @return        false for an unknown serial.
     *
     * @note Safe to call without a resync.
     */
    bool setVcDriverFaults(uint32_t serial, const DriverFaults &faults);
    /**
     * @brief Set a PC's driver-fault injection.
     * @param serial  PC serial (numeric form).
     * @param faults  Driver faults to apply.
     * @return        false for an unknown serial.
     *
     * @note Safe to call without a resync.
     */
    bool setPcDriverFaults(uint32_t serial, const DriverFaults &faults);

    /**
     * @brief Mark a VC's moisture delivery as timed out (D11).
     * @param serial  VC serial (numeric form).
     */
    void setMoistureTimeout(uint32_t serial);
    /**
     * @brief Clear a VC's moisture-delivery timeout flag.
     * @param serial  VC serial (numeric form).
     */
    void clearMoistureTimeout(uint32_t serial);

    /**
     * @brief Test whether the network has been configured.
     * @return true once resync() has configured the bus.
     */
    bool configured() const { return ran_; }

private:
    void observeModelSession(const SimTopology &topo, int64_t now_us);
    ModelSessionEvidence model_session_{};
    uint64_t previous_model_generation_ = 0;
    irr_time_us model_quiet_us_ = 0;
    irr_time_us model_max_age_us_ = 0;
    irr_time_us model_first_sample_us_ = IRR_TIME_NEVER;
    bool model_configured_ = false;
    bool model_reset_witness_ = false;
    bool model_dispatched_ = false;
    struct PcNode {
        uint32_t serial = 0;           /**< Numeric PC serial. */
        int pc_id = 0;                 /**< Topology PC id. */
        uint8_t address = 0;           /**< Discovered bus address (0 = unassigned). */
        bool present = false;          /**< Whether the node participates in discovery. */
        bool fault_rs485 = false;      /**< RS-485 fault input. */
        bool fault_leak = false;       /**< Leak fault input. */
        bool fault_config_storage = false; /**< Config-storage fault input. */
        bool fault_pump = false;       /**< Pump fault input. */
        bool fault_valve = false;      /**< Valve fault input. */
        bool fault_water_meter = false; /**< Water-meter fault input. */
        bool fault_flow = false;       /**< No-flow fault input. */
        bool fault_pressure_diff = false; /**< Derived pressure-difference diagnostic. */
        DriverFaults faults;           /**< Driver-level fault injection. */
        uint8_t active_pump = 0;       /**< 0 auto, 1 main, 2 reserve. */
        uint32_t pump_cycles = 0;      /**< Accumulated pump start cycles. */
        uint32_t pump_runtime_s = 0;   /**< Accumulated pump runtime in seconds. */
        int64_t delivered_ml = 0;      /**< Lifetime delivered volume in milliliters. */
        int64_t pressure1_pa = 0;      /**< Inlet pressure in pascals. */
        int64_t pressure2_pa = 0;      /**< Outlet pressure in pascals. */
        int32_t flow_ml_min = 0;       /**< Measured flow in milliliters per minute. */
        bool pump_was_on = false;      /**< Previous-step pump state (cycle edge). */

        irr_pc_t core{};               /**< PC controller core. */
        irr_pc_inputs_t in{};          /**< Core input snapshot. */
        irr_pc_outputs_t out{};        /**< Core output snapshot. */
        uint64_t flow_pulses = 0;      /**< Accumulated flow pulses. */

        irr_node_t node{};             /**< Bus node runtime. */
        irr_byte_link_t link{};        /**< Byte link binding. */
        irr_bus_byte_link_ctx_t link_ctx{}; /**< Byte link context. */
        irr_pc_node_ctx_t node_ctx{};  /**< PC node application context. */
    };

    struct VcNode {
        uint32_t serial = 0;           /**< Numeric VC serial. */
        int pc_id = 0;                 /**< Owning topology PC id. */
        int line_id = 0;               /**< Owning topology line id. */
        int vc_id = 0;                 /**< VC id within the line. */
        uint8_t address = 0;           /**< Discovered bus address (0 = unassigned). */
        bool present = false;          /**< Whether the node participates in discovery. */
        int64_t light_lux = 0;         /**< Light reading in lux. */
        int64_t temp_mc = 0;           /**< Temperature in milli-degrees C. */
        int64_t moisture_pct = 0;      /**< Soil moisture in percent. */
        int64_t pressure_pa = 0;       /**< Pressure in pascals. */
        bool light_valid = false;      /**< Light reading validity. */
        bool temp_valid = false;       /**< Temperature reading validity. */
        bool moisture_valid = false;   /**< Moisture reading validity. */
        bool moisture_captured = false; /**< Whether a capture timestamp exists. */
        int64_t moisture_capture_us = 0; /**< Local moisture acquisition timestamp. */
        bool pressure_valid = false;   /**< Pressure reading validity. */
        bool fault_valve = false;      /**< Valve fault input. */
        bool fault_pressure_sensor = false; /**< Pressure-sensor fault input. */
        bool fault_temp_sensor = false; /**< Temperature-sensor fault input. */
        bool fault_light_sensor = false; /**< Light-sensor fault input. */
        bool fault_moisture_sensor = false; /**< Moisture-sensor fault input. */
        bool fault_moisture_timeout = false; /**< Moisture-delivery timeout flag. */
        DriverFaults faults;           /**< Driver-level fault injection. */
        static constexpr size_t kAdcRing = 16; /**< ADC delay ring size. */
        int64_t adc_moisture[kAdcRing] = {}; /**< Delayed ADC moisture samples. */
        size_t adc_pos = 0;            /**< Next ADC ring slot. */
        size_t adc_count = 0;          /**< Number of valid ADC ring entries. */
        irr_vc_t core{};               /**< VC controller core. */
        irr_vc_inputs_t in{};          /**< Core input snapshot. */
        irr_vc_outputs_t out{};        /**< Core output snapshot. */
        uint64_t local_operation_id = 0; /**< Local test/UI wrapper only. */
        irr_msg_vc_open_t open_intent{}; /**< Exact most recently sent OPEN intent. */

        irr_node_t node{};             /**< Bus node runtime. */
        irr_byte_link_t link{};        /**< Byte link binding. */
        irr_bus_byte_link_ctx_t link_ctx{}; /**< Byte link context. */
        irr_vc_node_ctx_t node_ctx{};  /**< VC node application context. */
    };

    uint8_t line_network_type_[IRR_WC_MAX_LINES] = {
        IRR_WC_NET_PYRAMID, IRR_WC_NET_PYRAMID,
        IRR_WC_NET_PYRAMID, IRR_WC_NET_PYRAMID};

    /** @brief Run HELLO/HELLO_ACK discovery and assign bus addresses. */
    void runDiscovery();
    /** @brief Build a VC core's peripheral inputs from its topology state. */
    void buildInputs(VcNode &vc, const VcState &vs, int64_t now_us);
    /** @brief Advance a VC core one step using the current inputs. */
    void advance(VcNode &vc, int64_t now_us);
    /** @brief Copy sensor values and validity from topology into a VC node. */
    void copySensors(VcNode &vc, const VcState &vs);
    /** @brief Send an identified VC command and await its correlated result. */
    bool sendCommand(VcNode &vc, const irr_msg_t &msg, int64_t now_us);
    bool exchange(irr_node_t &node, uint8_t address, const DriverFaults &faults,
                  const irr_msg_t &request, irr_msg_type_t response_type,
                  int64_t now_us, irr_msg_t *response, uint32_t device_id = 0);
    /** @brief Build a PC core's inputs from its topology state. */
    void buildPcInputs(PcNode &pc, const PcState &ps, int64_t now_us);
    /** @brief Send a PC command message and drive the bus to dispatch. */
    bool sendPcCommand(PcNode &pc, const irr_msg_t &msg, int64_t now_us);
    /** @brief Send a TELEMETRY request and collect the VC reply. */
    bool readTelemetry(VcNode &vc, int64_t now_us, irr_msg_telemetry_t *out);
    /** @brief Find a VC node by numeric serial. */
    VcNode *findBySerial(uint32_t serial);
    /** @brief Find a PC node by raw or role-qualified numeric serial. */
    PcNode *findPcBySerial(uint32_t serial);
    /** @brief Find a VC's topology state by PC/line/VC id. */
    const VcState *findVcState(const SimTopology &topo, int pc_id, int line_id,
                               int vc_id) const;
    /** @brief Find a PC's topology state by PC id. */
    const PcState *findPcState(const SimTopology &topo, int pc_id) const;

    irr_bus_t bus_{};
    irr_master_t master_{};
    irr_master_tx_result_t transport_fault_ = IRR_MASTER_TX_OK;
    irr_byte_link_t master_link_{};
    irr_bus_byte_link_ctx_t master_link_ctx_{};
    std::vector<PcNode> pcs_;
    std::vector<VcNode> vcs_;
    bool wc_fault_rs485_ = false;
    bool wc_fault_config_flash_ = false;
    bool wc_fault_oled_ = false;
    bool wc_fault_buzzer_ = false;
    bool ran_ = false;
    uint64_t next_local_operation_id_ = 0;

    /* Exchange statistics (system.md §5), accumulated by the sim RS-485 model. */
    uint32_t crc_errors_ = 0;
    uint32_t retries_ = 0;
    int64_t last_valid_response_us_ = -1;
    int64_t last_valid_response_age_us_ = -1;
    int64_t last_step_us_ = 0;

    static constexpr int64_t kLeaseUs = 60000000; /**< 60 s VC valve lease, microseconds. */
};

} /* namespace irr */

#endif /* IRR_SIM_WORLD_RS485_NETWORK_H */
