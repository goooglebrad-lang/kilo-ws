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
#include "controllers/vc/vc_controller.h"
#include "controllers/vc/vc_node.h"
#include "shared/comm/bus_byte_link.h"
#include "shared/comm/master_runtime.h"
#include "shared/comm/message.h"
#include "shared/comm/node_runtime.h"
#include "shared/comm/transport.h"
}

namespace irr {

class Rs485Network {
public:
    /* Rebuild the bus + VC cores to match `topo` and run discovery. */
    void resync(const SimTopology &topo);

    /* Feed each VC core its peripheral inputs and advance it one step. */
    void step(const SimTopology &topo, int64_t now_us);

    /* WC -> VC commands over the bus. Returns true when the valve changed. */
    bool applyOpen(uint32_t serial, int64_t now_us);
    bool applyClose(uint32_t serial, int64_t now_us);

    /* Fill the WC topology snapshot from the discovered network. */
    bool snapshot(irr_wc_topology_t *out) const;

    bool configured() const { return ran_; }

private:
    struct PcNode {
        uint32_t serial = 0;
        int pc_id = 0;
        uint8_t address = 0;
        bool present = false;
        bool fault_rs485 = false;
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
        bool pressure_valid = false;
        irr_vc_t core{};
        irr_vc_inputs_t in{};
        irr_vc_outputs_t out{};

        irr_node_t node{};
        irr_byte_link_t link{};
        irr_bus_byte_link_ctx_t link_ctx{};
        irr_vc_node_ctx_t node_ctx{};
    };

    void runDiscovery();
    void buildInputs(VcNode &vc, const VcState &vs, int64_t now_us);
    void advance(VcNode &vc, int64_t now_us);
    void copySensors(VcNode &vc, const VcState &vs);
    bool sendCommand(VcNode &vc, irr_msg_type_t type, int64_t now_us);
    VcNode *findBySerial(uint32_t serial);
    const VcState *findVcState(const SimTopology &topo, int pc_id, int line_id,
                               int vc_id) const;

    irr_bus_t bus_{};
    irr_master_t master_{};
    irr_byte_link_t master_link_{};
    irr_bus_byte_link_ctx_t master_link_ctx_{};
    std::vector<PcNode> pcs_;
    std::vector<VcNode> vcs_;
    bool wc_fault_rs485_ = false;
    bool ran_ = false;

    static constexpr int64_t kLeaseUs = 60000000; /* 60 s VC valve lease */
};

} /* namespace irr */

#endif /* IRR_SIM_WORLD_RS485_NETWORK_H */
