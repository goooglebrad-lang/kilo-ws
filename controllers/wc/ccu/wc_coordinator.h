#ifndef IRR_CONTROLLERS_WC_CCU_WC_COORDINATOR_H
#define IRR_CONTROLLERS_WC_CCU_WC_COORDINATOR_H

/*
 * WC (CCU) commissioning and delivery coordinator (S12).
 *
 * C++17 classes that own the WC-specific orchestration: a device inventory with
 * serial-to-destination binding and replacement, per-link supervision with
 * conservative lease bounds, and a serialized delivery sequencer that drives
 * the C actuator cores (irr_pc_t / irr_vc_t) through commands only.
 *
 * No parallel C orchestration exists for the deterministic runner: the same
 * classes run on host and target. All state is bounded, member-owned and
 * explicit; no heap, no exceptions, no RTTI.
 */

#include <stddef.h>
#include <stdint.h>

#include "shared/control/time.h"

namespace irr {
namespace wc {

enum class DeviceRole : uint8_t {
    Pc = 0,
    Vc = 1,
    Psu = 2,
    Ccu = 3
};

static constexpr int kNoDestination = -1;
/* One RS-485 inventory covers up to 32 VCs, 4 PCs, and the PSU (D9). */
static constexpr size_t kMaxDevices = 40;
static constexpr size_t kMaxQueue = 4;
/* One watering destination per VC (32) plus one per VC-less line (4). */
static constexpr int kMaxDestinations = 36;

struct DeviceRecord {
    uint32_t serial = 0;
    DeviceRole role = DeviceRole::Vc;
    uint32_t address = 0;
    int destination = kNoDestination;
    uint32_t revision = 0;
    bool armed = false;

    /* Preserved identity across a serial replacement (SC86). */
    uint64_t lifetime_volume_ul = 0;
    uint32_t lifetime_cycles = 0;

    /* Runtime supervision (mutated by DeviceSupervisor). */
    bool link_up = false;
    bool awaiting_ack = false;
    irr_time_us last_heard_us = 0;
    irr_time_us lease_expiry_us = 0;
};

class CommissioningCoordinator {
public:
    /* Adds a device. Returns false on duplicate serial or full inventory. */
    bool addDevice(uint32_t serial, DeviceRole role, uint32_t address);

    /* Binds a serial to a destination group. Returns false on conflict. */
    bool bindDestination(uint32_t serial, int destination);

    /* Replaces a serial, preserving historical identity but separating
     * calibration/counters and requiring explicit re-arming (SC86). */
    bool replaceDevice(uint32_t old_serial, uint32_t new_serial,
                       uint32_t new_address);

    bool setRevision(uint32_t serial, uint32_t revision);
    bool arm(uint32_t serial);
    bool disarm(uint32_t serial);

    /* Topology validation: no duplicate destinations, no unbound active VC. */
    bool validateTopology() const;

    DeviceRecord *find(uint32_t serial);
    const DeviceRecord *find(uint32_t serial) const;
    DeviceRecord *findByDestination(int destination);
    const DeviceRecord *findByDestination(int destination) const;
    size_t count() const { return count_; }
    DeviceRecord *at(size_t i);

private:
    DeviceRecord devices_[kMaxDevices];
    size_t count_ = 0;
};

class DeviceSupervisor {
public:
    explicit DeviceSupervisor(CommissioningCoordinator &commissioning)
        : commissioning_(commissioning) {}

    void noteLink(uint32_t serial, bool up, irr_time_us now);
    void markAckPending(uint32_t serial, bool pending, irr_time_us now);
    void setLease(uint32_t serial, irr_time_us expiry_us);

    bool reachable(uint32_t serial) const;
    bool leaseHolds(uint32_t serial, irr_time_us now) const;
    bool hasPendingAck(uint32_t serial) const;

    /* Conservative lease bound: the confirmed VC lease must exceed the PC
     * permit plus stop/clock-drift margins (SC78). */
    bool permitAllowed(uint32_t vc_serial, irr_time_us pc_permit_us,
                       irr_time_us margin_us, irr_time_us now) const;

    /* Reconnection clears link uncertainty only; it never resumes a dose. */
    void reconcileReconnect(uint32_t serial, irr_time_us now);

private:
    CommissioningCoordinator &commissioning_;
};

struct DeliveryRequest {
    int destination = kNoDestination;
    uint32_t vc_serial = 0;
    uint32_t pc_serial = 0;
    uint8_t valve_index = 0; /* PC outlet (0..3) for this delivery's line */
    uint64_t volume_ul = 0;
    irr_time_us deadline = 0;
    irr_time_us pc_permit_us = 0;
};

enum class DeliveryPhase : uint8_t {
    Idle = 0,
    PrepareVc = 1,     /* open the VC under a bounded lease */
    AwaitVcAck = 2,    /* pump waits for safe reconciliation (SC27) */
    StartPc = 3,       /* VC confirmed, start PC under a permit */
    Delivering = 4,    /* monitoring progress */
    StopRequested = 5, /* dose complete -> stop PC */
    Isolating = 6,     /* close VC, verify isolation */
    Done = 7,          /* durable outcome recorded */
    Aborted = 8        /* terminal; never resumes (SC77) */
};

enum class WcCmdKind : uint8_t {
    None = 0,
    VcOpen = 1,
    VcClose = 2,
    VcRenew = 3,
    PcStart = 4,
    PcStop = 5,
    PcRenew = 6
};

struct WcCommand {
    WcCmdKind kind = WcCmdKind::None;
    uint32_t serial = 0;
    irr_time_us lease_us = 0;
};

class WateringCoordinator {
public:
    struct Feedback {
        bool vc_open_ack = false;      /* destination VC reported open */
        bool vc_closed_ack = false;    /* destination VC reported closed */
        bool pc_terminal = false;      /* PC reached STOPPED/FAULT */
        bool pc_dose_complete = false;
        uint64_t pc_dose_ul = 0;
    };

    WateringCoordinator(CommissioningCoordinator &commissioning,
                        DeviceSupervisor &supervisor);

    bool enqueue(const DeliveryRequest &request);

    /* Advance one sequencing step and return the command to apply. */
    WcCommand step(irr_time_us now, const Feedback &fb);

    /* Manual serious-fault abort; the operation terminates, never resumes. */
    void abort(irr_time_us now);

    /* Report a device reconnection after an abort (clears link only). */
    void reconcileReconnect(uint32_t serial, irr_time_us now);

    bool active() const { return phase_ != DeliveryPhase::Idle; }
    DeliveryPhase phase() const { return phase_; }
    const DeliveryRequest &current() const { return active_; }
    uint64_t volumeAccounted(int destination) const;

    /* Uncertain isolation (SC70) inhibits the destination until reconciled. */
    void inhibitDestination(int destination);
    bool isInhibited(int destination) const;

    /* Lease margins applied before starting the PC. The communication margin
     * covers the VC-open acknowledgement round-trip so the remaining confirmed
     * lease still exceeds the PC permit plus stop/clock-drift margins. */
    static constexpr irr_time_us kStopMarginUs = 1000000;   /* 1 s */
    static constexpr irr_time_us kDriftMarginUs = 500000;   /* 0.5 s */
    static constexpr irr_time_us kCommMarginUs = 1000000;   /* 1 s */

private:
    static irr_time_us leaseFor(const DeliveryRequest &r);
    WcCommand openVc(const DeliveryRequest &r, irr_time_us now);

    CommissioningCoordinator &commissioning_;
    DeviceSupervisor &supervisor_;

    DeliveryRequest queue_[kMaxQueue];
    size_t queue_head_ = 0;
    size_t queue_count_ = 0;

    DeliveryRequest active_;
    DeliveryPhase phase_ = DeliveryPhase::Idle;

    uint64_t accounted_ul_[kMaxDestinations] = {0};
    bool inhibited_[kMaxDestinations] = {false};
};

} /* namespace wc */
} /* namespace irr */

#endif /* IRR_CONTROLLERS_WC_CCU_WC_COORDINATOR_H */
