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

#include "shared/control/operation.h"
#include "shared/control/quality.h"
#include "shared/control/time.h"
#include "shared/data/operation_store.h"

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
    bool retired = false; /* replacement keeps history, never live authority */

    /* Preserved identity across a serial replacement (SC86). */
    uint64_t lifetime_volume_ul = 0;
    uint32_t lifetime_cycles = 0;

    /* Runtime supervision (mutated by DeviceSupervisor). */
    bool link_up = false;
    bool awaiting_ack = false;
    irr_time_us last_heard_us = 0;
    irr_time_us lease_expiry_us = 0;
};

struct ZoneBinding {
    irr_zone_id_t zone_id = IRR_ZONE_ID_NONE;
    int destination = kNoDestination;
    irr_operation_binding_t target{};
};

class CommissioningCoordinator {
public:
    /* Adds a device. Returns false on duplicate serial or full inventory. */
    bool addDevice(uint32_t serial, DeviceRole role, uint32_t address);

    /* Binds a serial to a destination group. Returns false on conflict. */
    bool bindDestination(uint32_t serial, int destination);

    /* Explicit commissioned identity, never allocated from a destination or
     * discovered serial. Existing bindings are immutable except replacement;
     * identical publication is idempotent. A durable config owner is still
     * required to populate these after startup. */
    bool bindZone(irr_zone_id_t zone_id, int destination, uint32_t pc_serial,
                  uint32_t vc_serial, uint8_t physical_outlet);
    const ZoneBinding *zoneForDestination(int destination) const;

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
    const DeviceRecord *at(size_t i) const;

private:
    DeviceRecord devices_[kMaxDevices];
    size_t count_ = 0;
    ZoneBinding zones_[kMaxDestinations];
    size_t zone_count_ = 0;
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
    irr_operation_trigger_t trigger = IRR_OP_TRIGGER_MANUAL;
    uint32_t expected_config_revision = 0;
    irr_operation_id_t operation_id = IRR_OPERATION_ID_NONE;
    irr_zone_id_t zone_id = IRR_ZONE_ID_NONE; /* resolved by admission owner */
    irr_time_us window_start_us = IRR_TIME_NEVER;
    irr_time_us window_close_us = IRR_TIME_NEVER;
    int64_t civil_open_epoch_s = 0;
    int64_t civil_close_epoch_s = 0;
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
    Aborted = 8,       /* bounded stop/isolation, then terminal (SC77) */
    Aborting = 9       /* manual abort: stop PC + close VC before terminal */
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
    /* Target operation for PC_START, PC_STOP and PC_RENEW. */
    irr_operation_id_t operation_id = IRR_OPERATION_ID_NONE;
    /* Per-operation renewal transaction sequence for PC_RENEW. */
    uint32_t renewal_seq = 0;
};

class WateringCoordinator {
public:
    struct Feedback {
        bool vc_open_ack = false;      /* destination VC reported open */
        bool vc_closed_ack = false;    /* destination VC reported closed */
        bool pc_terminal = false;      /* PC reached STOPPED/FAULT */
        bool pc_fault = false;         /* PC reported a latched fault */
        bool pc_dose_complete = false;
        uint64_t pc_dose_ul = 0;       /* usable only when pc_dose_validity == VALID */
        irr_validity_t pc_dose_validity = IRR_VALIDITY_UNKNOWN;
    };

    WateringCoordinator(CommissioningCoordinator &commissioning,
                        DeviceSupervisor &supervisor);
    WateringCoordinator(const WateringCoordinator &) = delete;
    WateringCoordinator &operator=(const WateringCoordinator &) = delete;
    WateringCoordinator(WateringCoordinator &&) = delete;
    WateringCoordinator &operator=(WateringCoordinator &&) = delete;

    /*
     * Bind a durable operation store. Once attached, admission requires a
     * recovered store and every irreversible hydraulic command is preceded by a
     * durable dispatch intent. Standalone harnesses may remain unattached, but
     * an attachment is permanent: no detach/replacement or live transition.
     * The product runtime binds its required-identity store in its constructor.
     */
    bool attachOperationStore(irr_operation_store_t *store) {
        if (store == nullptr) return false;
        if (store_ != nullptr) return store_ == store;
        if (active() || hasQueuedWork()) return false;
        store_ = store;
        return true;
    }
    bool operationStoreReady() const
    {
        return store_ != nullptr && store_->ready;
    }

    /* Durable admission requires the admission time for window/expiry checks.
     * Optional admitted_id is set only after successful queue publication and
     * cleared on rejection, so policy completion can match this exact work. */
    bool enqueue(const DeliveryRequest &request, irr_time_us now_us,
                 irr_operation_id_t *admitted_id = nullptr);
    /* Legacy no-time form: rejected when a durable store is attached. */
    bool enqueue(const DeliveryRequest &request);

    /* Advance one sequencing step. A finite civil window requires current
     * authoritative local epoch seconds; default -1 grants no calendar-bound
     * hydraulic start. Safety stop/isolation and bounded manual work continue. */
    WcCommand step(irr_time_us now, const Feedback &fb, int64_t civil_epoch_s = -1);

    /*
     * Operation-scoped stop. When `id` matches the active operation, only that
     * operation is asked to stop; unrelated queued operations remain eligible.
     * A true return for an active match means the stop request was accepted and
     * asynchronous bounded abort/isolation will commit the terminal result; it
     * does not mean a terminal result is durable yet. When `id` matches a
     * queued operation, exactly that entry is removed without disturbing the
     * active operation or the rest of the queue; true means the CANCELLED
     * terminal was durably recorded when a store is attached. Without a store
     * the cancellation is volatile and the product runtime does not use that
     * path. A stale, unknown
     * or already-terminal ID is a no-op. False means no live operation matched
     * or the attached store could not record the queued cancellation; in the
     * latter case admission is fenced.
     */
    bool stopOperation(irr_operation_id_t id, irr_time_us now_us);

    /* Safety-wide abort: cancel every queued operation and abort the active
     * one. This is the explicit STOP_ALL path; the operation never resumes. */
    void abortAll(irr_time_us now_us);

    /* Legacy spelling of abortAll(). */
    void abort(irr_time_us now);

    /* Report a device reconnection after an abort (clears link only). */
    void reconcileReconnect(uint32_t serial, irr_time_us now);

    bool active() const { return phase_ != DeliveryPhase::Idle; }
    bool hasQueuedWork() const { return queue_count_ != 0; }
    DeliveryPhase phase() const { return phase_; }
    const DeliveryRequest &current() const { return active_; }
    uint64_t volumeAccounted(int destination) const;

    /* Uncertain isolation (SC70) inhibits the destination and, for a shared
     * hydraulic hazard, every destination on the same PC (F43). */
    void inhibitDestination(int destination);
    bool isInhibited(int destination) const;
    /* True when any known inhibited destination belongs to this PC. Used at
     * admission so a new destination cannot bypass an inhibited PC scope. */
    bool pcScopeInhibited(uint32_t pc_serial) const;
    /* Fail closed when the shared hazard scope is unknown (e.g., after restart
     * before PC binding is reconstructed). */
    void inhibitAllDestinations();
    /* Explicit clear after re-arm/reconciliation (F43). */
    void clearInhibition(int destination);

    /* Lease margins applied before starting the PC. The communication margin
     * covers the VC-open acknowledgement round-trip so the remaining confirmed
     * lease still exceeds the PC permit plus stop/clock-drift margins. */
    static constexpr irr_time_us kStopMarginUs = 1000000;   /* 1 s */
    static constexpr irr_time_us kDriftMarginUs = 500000;   /* 0.5 s */
    static constexpr irr_time_us kCommMarginUs = 1000000;   /* 1 s */
    /* A STOP command must yield terminal evidence within the stop envelope plus
     * one communication round-trip. Once this expires (or the PC link is lost),
     * isolation proceeds without waiting forever on an unconfirmed pump stop;
     * the outcome remains uncertain. */
    static constexpr irr_time_us kPcTerminalTimeoutUs =
        kStopMarginUs + kCommMarginUs;
    /* A CLOSE command must yield closed-position confirmation within the VC
     * close-travel window plus one communication round-trip. Once this expires
     * (or the VC link is lost), closure is uncertain: the destination is
     * inhibited and the operation terminates without claiming isolation. */
    static constexpr irr_time_us kVcCloseTimeoutUs = kCommMarginUs;

private:
    friend class CcuRuntime;
    void stopForSafety(irr_time_us now_us);
    bool bindingMatches(const DeliveryRequest &request) const;
    /* Necessary temporal capacity, not a calibrated volume/flow prediction.
     * Hard expiry includes queue/setup/delivery; reserve stop/isolation after it
     * and one full permit before it. Manual work without a window is unchanged. */
    bool windowFeasible(const DeliveryRequest &request, irr_time_us now,
                         bool include_queue) const;
    static irr_time_us leaseFor(const DeliveryRequest &r);
    WcCommand openVc(const DeliveryRequest &r, irr_time_us now);
    bool recordDispatchIntent(irr_operation_phase_t phase, irr_time_us now);
    bool recordTerminal(irr_operation_outcome_t outcome, irr_time_us now,
                        uint8_t isolation_quality);
    void noteMeasuredVolume(const Feedback &fb);
    void cancelQueued(irr_time_us now);
    bool cancelQueuedOperation(irr_operation_id_t id, irr_time_us now);
    bool finishQueuedCancellation(const DeliveryRequest &r, irr_time_us now);
    void abortActive();
    void beginActive(const DeliveryRequest &request);
    void notePcStopRequested(irr_time_us now);
    bool pcStopWaitExhausted(irr_time_us now) const;
    void noteVcCloseRequested(irr_time_us now);
    bool vcCloseWaitExhausted(irr_time_us now) const;
    /* Fail closed for the active PC's shared hydraulic scope when the pump stop
     * was ordered but never confirmed. */
    void inhibitUnconfirmedStopScope();

    CommissioningCoordinator &commissioning_;
    DeviceSupervisor &supervisor_;

    DeliveryRequest queue_[kMaxQueue];
    size_t queue_head_ = 0;
    size_t queue_count_ = 0;

    DeliveryRequest active_;
    DeliveryPhase phase_ = DeliveryPhase::Idle;
    bool vc_opened_ = false; /* active delivery opened its VC */
    bool pc_started_ = false; /* active delivery started its PC */
    irr_operation_id_t next_operation_id_ = 1; /* monotonic, never reused */
    irr_operation_store_t *store_ = nullptr;
    bool active_dispatch_intent_ = false;
    bool active_dose_complete_ = false;
    bool active_pc_fault_ = false;       /* fault observed for this operation */
    bool active_stop_confirmed_ = false; /* terminal observed after PcStop */
    bool active_cancel_requested_ = false;
    bool active_terminal_meter_valid_ = false;
    bool store_fenced_ = false;
    irr_time_us pc_stop_requested_us_ = IRR_TIME_NEVER;
    irr_time_us vc_close_requested_us_ = IRR_TIME_NEVER;
    uint64_t active_measured_ul_ = 0;
    bool active_measured_observed_ = false;
    uint8_t active_isolation_quality_ = (uint8_t)IRR_ISOLATION_NONE;

    uint64_t accounted_ul_[kMaxDestinations] = {0};
    bool inhibited_[kMaxDestinations] = {false};
    uint32_t pc_of_destination_[kMaxDestinations] = {0}; /* shared-resource scope */
};

} /* namespace wc */
} /* namespace irr */

#endif /* IRR_CONTROLLERS_WC_CCU_WC_COORDINATOR_H */
