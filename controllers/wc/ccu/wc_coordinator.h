#ifndef IRR_CONTROLLERS_WC_CCU_WC_COORDINATOR_H
#define IRR_CONTROLLERS_WC_CCU_WC_COORDINATOR_H

/**
 * @file wc_coordinator.h
 * @brief WC commissioning, supervision and serialized delivery sequencing.
 * @req WC-T-007
 * @req WC-T-008
 *
 * C++17 classes own the WC-specific orchestration: a device inventory with
 * serial-to-destination binding and replacement, per-link supervision with
 * conservative lease bounds, and a delivery sequencer that drives the C
 * actuator cores through commands only. All state is bounded and member-owned.
 */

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

/**
 * @brief Device role on the RS-485 bus.
 */
enum class DeviceRole : uint8_t {
    Pc = 0,   /**< pump controller */
    Vc = 1,   /**< valve controller */
    Psu = 2,  /**< power supply unit */
    Ccu = 3   /**< central control unit */
};

/** @brief Sentinel destination meaning "unbound". */
static constexpr int kNoDestination = -1;
/* One RS-485 inventory covers up to 32 VCs, 4 PCs, and the PSU (D9). */
/** @brief Maximum number of inventory devices. */
static constexpr size_t kMaxDevices = 40;
/** @brief Maximum number of queued deliveries. */
static constexpr size_t kMaxQueue = 4;
/* One watering destination per VC (32) plus one per VC-less line (4). */
/** @brief Maximum number of watering destinations. */
static constexpr int kMaxDestinations = 36;

/**
 * @brief Inventory record for one commissioned device.
 */
struct DeviceRecord {
    uint32_t serial = 0;          /**< device serial */
    DeviceRole role = DeviceRole::Vc; /**< device role */
    uint32_t address = 0;         /**< bus address */
    int destination = kNoDestination; /**< bound destination */
    uint32_t revision = 0;        /**< configuration revision */
    bool armed = false;           /**< explicitly armed for actuation */
    bool retired = false; /**< replacement keeps history, never live authority */

    /* Preserved identity across a serial replacement (SC86). */
    uint64_t lifetime_volume_ul = 0; /**< preserved lifetime volume */
    uint32_t lifetime_cycles = 0;    /**< preserved lifetime cycle count */

    /* Runtime supervision (mutated by DeviceSupervisor). */
    bool link_up = false;         /**< link is reachable */
    bool awaiting_ack = false;    /**< an ACK is pending */
    irr_time_us last_heard_us = 0; /**< last observed traffic instant */
    irr_time_us lease_expiry_us = 0; /**< confirmed lease expiry instant */
};

/**
 * @brief Binding between a destination and its durable zone identity.
 */
struct ZoneBinding {
    irr_zone_id_t zone_id = IRR_ZONE_ID_NONE; /**< durable zone id */
    int destination = kNoDestination;         /**< destination index */
    irr_operation_binding_t target{};         /**< physical target binding */
};

/**
 * @brief Device inventory with serial-to-destination binding and replacement.
 */
class CommissioningCoordinator {
public:
    /**
     * @brief Add a device.
     * @param serial   Device serial.
     * @param role     Device role.
     * @param address  Bus address.
     * @return         false on duplicate serial or full inventory.
     */
    bool addDevice(uint32_t serial, DeviceRole role, uint32_t address);

    /**
     * @brief Bind a serial to a destination group.
     * @param serial       Device serial.
     * @param destination  Destination index.
     * @return             false on conflict or invalid input.
     */
    bool bindDestination(uint32_t serial, int destination);

    /* Explicit commissioned identity, never allocated from a destination or
     * discovered serial. Existing bindings are immutable except replacement;
     * identical publication is idempotent. A durable config owner is still
     * required to populate these after startup. */
    /**
     * @brief Publish an explicit commissioned zone identity.
     *
     * Never allocated from a destination or discovered serial. Existing
     * bindings are immutable except replacement; identical publication is
     * idempotent.
     *
     * @param zone_id         Durable zone id.
     * @param destination     Destination index.
     * @param pc_serial       PC serial.
     * @param vc_serial       VC serial, 0 for a VC-less line.
     * @param physical_outlet PC outlet (0..3).
     * @return                true when bound or already identical.
     */
    bool bindZone(irr_zone_id_t zone_id, int destination, uint32_t pc_serial,
                  uint32_t vc_serial, uint8_t physical_outlet);
    /**
     * @brief Find the zone binding for a destination.
     * @param destination  Destination index.
     * @return             Binding, or NULL when unbound.
     */
    const ZoneBinding *zoneForDestination(int destination) const;

    /* Replaces a serial, preserving historical identity but separating
     * calibration/counters and requiring explicit re-arming (SC86). */
    /**
     * @brief Replace a device serial while preserving historical identity.
     *
     * Calibration and counters are separated and the new serial requires
     * explicit re-arming (SC86).
     *
     * @param old_serial   Serial being replaced.
     * @param new_serial   Replacement serial.
     * @param new_address  Replacement bus address.
     * @return             true when replaced.
     */
    bool replaceDevice(uint32_t old_serial, uint32_t new_serial,
                       uint32_t new_address);

    /**
     * @brief Set a device's configuration revision.
     * @param serial    Device serial.
     * @param revision  New revision.
     * @return          true when updated.
     */
    bool setRevision(uint32_t serial, uint32_t revision);
    /**
     * @brief Arm a device for actuation.
     * @param serial  Device serial.
     * @return        true when armed.
     */
    bool arm(uint32_t serial);
    /**
     * @brief Disarm a device.
     * @param serial  Device serial.
     * @return        true when disarmed.
     */
    bool disarm(uint32_t serial);

    /* Topology validation: no duplicate destinations, no unbound active VC. */
    /**
     * @brief Validate the inventory topology.
     * @return false on duplicate destinations.
     */
    bool validateTopology() const;

    /**
     * @brief Find a device by serial.
     * @param serial  Device serial.
     * @return        Device record, or NULL when absent.
     */
    DeviceRecord *find(uint32_t serial);
    /**
     * @brief Find a device by serial (const).
     * @param serial  Device serial.
     * @return        Device record, or NULL when absent.
     */
    const DeviceRecord *find(uint32_t serial) const;
    /**
     * @brief Find a device by destination.
     * @param destination  Destination index.
     * @return             Device record, or NULL when unbound.
     */
    DeviceRecord *findByDestination(int destination);
    /**
     * @brief Find a device by destination (const).
     * @param destination  Destination index.
     * @return             Device record, or NULL when unbound.
     */
    const DeviceRecord *findByDestination(int destination) const;
    /**
     * @brief Number of inventory devices.
     * @return Device count.
     */
    size_t count() const { return count_; }
    /**
     * @brief Access a device by index.
     * @param i  Device index.
     * @return   Device record, or NULL when out of range.
     */
    DeviceRecord *at(size_t i);
    /**
     * @brief Access a device by index (const).
     * @param i  Device index.
     * @return   Device record, or NULL when out of range.
     */
    const DeviceRecord *at(size_t i) const;

private:
    DeviceRecord devices_[kMaxDevices]; /**< inventory devices */
    size_t count_ = 0;                  /**< number of devices */
    ZoneBinding zones_[kMaxDestinations]; /**< zone bindings */
    size_t zone_count_ = 0;             /**< number of zone bindings */
};

/**
 * @brief Per-link supervision over the commissioning inventory.
 */
class DeviceSupervisor {
public:
    /**
     * @brief Construct a supervisor over an inventory.
     * @param commissioning  Inventory that must outlive the supervisor.
     */
    explicit DeviceSupervisor(CommissioningCoordinator &commissioning)
        : commissioning_(commissioning) {}

    /**
     * @brief Record link state for a device.
     * @param serial  Device serial.
     * @param up      Whether the link is up.
     * @param now     Current monotonic instant.
     */
    void noteLink(uint32_t serial, bool up, irr_time_us now);
    /**
     * @brief Record pending-ACK state for a device.
     * @param serial   Device serial.
     * @param pending  Whether an ACK is pending.
     * @param now      Current monotonic instant.
     */
    void markAckPending(uint32_t serial, bool pending, irr_time_us now);
    /**
     * @brief Record a confirmed lease expiry.
     * @param serial     Device serial.
     * @param expiry_us  Absolute lease expiry instant.
     */
    void setLease(uint32_t serial, irr_time_us expiry_us);

    /**
     * @brief True when the device link is up.
     * @param serial  Device serial.
     * @return        true when reachable.
     */
    bool reachable(uint32_t serial) const;
    /**
     * @brief True when the confirmed lease still holds.
     * @param serial  Device serial.
     * @param now     Current monotonic instant.
     * @return        true when the lease has not expired.
     */
    bool leaseHolds(uint32_t serial, irr_time_us now) const;
    /**
     * @brief True when an ACK is pending for the device.
     * @param serial  Device serial.
     * @return        true when awaiting an ACK.
     */
    bool hasPendingAck(uint32_t serial) const;

    /* Conservative lease bound: the confirmed VC lease must exceed the PC
     * permit plus stop/clock-drift margins (SC78). */
    /**
     * @brief Check that the VC lease can cover the PC permit plus margins.
     * @param vc_serial    VC serial.
     * @param pc_permit_us PC permit duration.
     * @param margin_us    Required margin.
     * @param now          Current monotonic instant.
     * @return             true when the lease is sufficient.
     */
    bool permitAllowed(uint32_t vc_serial, irr_time_us pc_permit_us,
                       irr_time_us margin_us, irr_time_us now) const;

    /* Reconnection clears link uncertainty only; it never resumes a dose. */
    /**
     * @brief Report a reconnection.
     *
     * Clears link uncertainty only; it never resumes a dose.
     *
     * @param serial  Device serial.
     * @param now     Current monotonic instant.
     */
    void reconcileReconnect(uint32_t serial, irr_time_us now);

private:
    CommissioningCoordinator &commissioning_; /**< inventory reference */
};

/**
 * @brief One requested delivery from admission through terminal outcome.
 */
struct DeliveryRequest {
    int destination = kNoDestination; /**< destination index */
    uint32_t vc_serial = 0;           /**< destination VC serial, 0 for VC-less */
    uint32_t pc_serial = 0;           /**< PC serial */
    uint8_t valve_index = 0; /**< PC outlet (0..3) for this delivery's line */
    uint64_t volume_ul = 0;           /**< requested volume in microlitres */
    irr_time_us deadline = 0;         /**< absolute delivery deadline */
    irr_time_us pc_permit_us = 0;     /**< PC permit duration */
    bool permit_until_deadline = false; /**< opt-in pre-dispatch cap, not a fixed grant */
    irr_operation_trigger_t trigger = IRR_OP_TRIGGER_MANUAL; /**< operation trigger */
    uint32_t expected_config_revision = 0; /**< expected config revision */
    irr_operation_id_t operation_id = IRR_OPERATION_ID_NONE; /**< durable operation id */
    irr_zone_id_t zone_id = IRR_ZONE_ID_NONE; /**< resolved by admission owner */
    irr_time_us window_start_us = IRR_TIME_NEVER; /**< watering-window open instant */
    irr_time_us window_close_us = IRR_TIME_NEVER; /**< watering-window close instant */
    int64_t civil_open_epoch_s = 0;  /**< civil window open epoch seconds */
    int64_t civil_close_epoch_s = 0; /**< civil window close epoch seconds */
    irr_operation_client_key_t client_key{}; /**< explicit client retry identity */
    bool derived_window = false; /**< manual timing derived by owner */
};

/**
 * @brief Delivery sequencing phase.
 */
enum class DeliveryPhase : uint8_t {
    Idle = 0,          /**< no active delivery */
    PrepareVc = 1,     /**< open the VC under a bounded lease */
    AwaitVcAck = 2,    /**< pump waits for safe reconciliation (SC27) */
    StartPc = 3,       /**< VC confirmed, start PC under a permit */
    Delivering = 4,    /**< monitoring progress */
    StopRequested = 5, /**< dose complete -> stop PC */
    Isolating = 6,     /**< close VC, verify isolation */
    Done = 7,          /**< durable outcome recorded */
    Aborted = 8,       /**< bounded stop/isolation, then terminal (SC77) */
    Aborting = 9       /**< manual abort: stop PC + close VC before terminal */
};

/**
 * @brief Kind of bus command produced by the sequencer.
 */
enum class WcCmdKind : uint8_t {
    None = 0,    /**< no command */
    VcOpen = 1,  /**< open the VC */
    VcClose = 2, /**< close the VC */
    VcRenew = 3, /**< renew the VC lease */
    PcStart = 4, /**< start the PC */
    PcStop = 5,  /**< stop the PC */
    PcRenew = 6  /**< renew the PC permit */
};

/**
 * @brief One command to apply to the actuator cores.
 */
struct WcCommand {
    WcCmdKind kind = WcCmdKind::None; /**< command kind */
    uint32_t serial = 0;              /**< target serial */
    irr_time_us lease_us = 0;         /**< requested lease duration */
    /* Target operation for PC_START, PC_STOP and PC_RENEW. */
    irr_operation_id_t operation_id = IRR_OPERATION_ID_NONE; /**< target operation */
    /* Per-operation renewal transaction sequence for PC_RENEW. */
    uint32_t renewal_seq = 0;         /**< PC_RENEW transaction sequence */
};

/**
 * @brief Serialized delivery sequencer over the actuator cores.
 *
 * Drives the C actuator cores through commands only. All state is bounded and
 * member-owned; no heap, exceptions or RTTI are used.
 */
class WateringCoordinator {
public:
    static constexpr size_t kMaxPcScopes = 4;
    /* Trusted adapter input, not inferred from ACK, identity, profile or op ID.
     * bootstrap_zero means this session's qualified producer actually observed
     * stopped outputs and zero flow, not merely an idle software state. */
    struct FreshSessionEvidence {
        uint32_t pc_serial = 0;
        uint64_t domain = 0;
        uint64_t generation = 0;
        irr_time_us sampled_us = IRR_TIME_NEVER;
        bool qualified = false;
        bool bootstrap_zero = false;
        uint64_t flow_pulses = 0;
    };
    struct QuiescenceCertificate {
        FreshSessionEvidence session{};
        irr_time_us observed_us = IRR_TIME_NEVER;
        uint64_t pulses = 0;
        uint8_t basis = 0;
        bool valid = false;
    };
    bool noteFreshSession(const FreshSessionEvidence &evidence);
    bool quiescenceCertificate(uint32_t pc_serial, irr_time_us now,
                               QuiescenceCertificate &out);
    void invalidateQuiescence();
    /**
     * @brief Feedback observed for the current tick.
     */
    struct Feedback {
        bool vc_open_ack = false;      /**< destination VC reported open */
        bool vc_closed_ack = false;    /**< destination VC reported closed */
        uint64_t common_flow_pulses = 0; /**< cumulative common Hall counter, not dose */
        irr_validity_t common_flow_validity = IRR_VALIDITY_UNKNOWN;
        irr_time_us common_flow_sampled_us = IRR_TIME_NEVER;
        bool pc_terminal = false;      /**< PC reached STOPPED/FAULT */
        bool pc_fault = false;         /**< PC reported a latched fault */
        bool pc_dose_complete = false; /**< PC reported the dose complete */
        uint64_t pc_dose_ul = 0; /**< usable only when pc_dose_validity == VALID */
        irr_validity_t pc_dose_validity = IRR_VALIDITY_UNKNOWN; /**< dose validity */
    };

    /**
     * @brief Construct a sequencer over the given coordinators.
     * @param commissioning  Inventory that must outlive the sequencer.
     * @param supervisor     Supervisor that must outlive the sequencer.
     */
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
    /**
     * @brief Bind the durable operation store.
     *
     * Once attached, admission requires a recovered store and each irreversible
     * hydraulic command is preceded by a durable dispatch intent. Attachment is
     * permanent: no detach, replacement or live transition is allowed.
     *
     * @param store  Operation store, or NULL.
     * @return       true when attached or already the same store.
     */
    /** Explicit commissioning before storage attachment or work; no default proof. */
    bool configureFlowObservation(irr_time_us quiet_us, irr_time_us max_age_us,
                                  bool meter_qualified);

    bool attachOperationStore(irr_operation_store_t *store) {
        if (store == nullptr) return false;
        if (store_ != nullptr) return store_ == store;
        if (active() || hasQueuedWork()) return false;
        store_ = store;
        return true;
    }
    /**
     * @brief True when an attached operation store is ready.
     * @return true when attached and ready.
     */
    bool operationStoreReady() const
    {
        return store_ != nullptr && store_->ready;
    }

    /* Durable admission requires the admission time for window/expiry checks.
     * Optional admitted_id is set only after successful queue publication and
     * cleared on rejection, so policy completion can match this exact work. */
    /**
     * @brief Admit and queue a delivery request.
     *
     * Durable admission requires @p now_us for window and expiry checks.
     *
     * @param request     Delivery request.
     * @param now_us      Admission time.
     * @param admitted_id Receives the admitted operation id, or NULL; cleared
     *                    on rejection.
     * @return            true when the request was queued.
     */
    bool enqueue(const DeliveryRequest &request, irr_time_us now_us,
                 irr_operation_id_t *admitted_id = nullptr);
    irr_operation_store_status_t lastAdmissionStatus() const { return last_admission_status_; }
    /* Legacy no-time form: rejected when a durable store is attached. */
    /**
     * @brief Legacy no-time admission form.
     * @param request  Delivery request.
     * @return         true when queued; rejected when a store is attached.
     */
    bool enqueue(const DeliveryRequest &request);

    /* Advance one sequencing step. A finite civil window requires current
     * authoritative local epoch seconds; default -1 grants no calendar-bound
     * hydraulic start. Safety stop/isolation and bounded manual work continue. */
    /**
     * @brief Advance one sequencing step.
     *
     * A finite civil window requires authoritative local epoch seconds; the
     * default -1 grants no calendar-bound hydraulic start. Safety
     * stop/isolation and bounded manual work continue.
     *
     * @param now            Current monotonic instant.
     * @param fb             Feedback for this tick.
     * @param civil_epoch_s  Authoritative local epoch seconds, or -1.
     * @return               Command to apply.
     */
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
    /**
     * @brief Stop the operation identified by @p id.
     *
     * An active match is accepted asynchronously and commits its terminal
     * later; a queued match is removed and, with a store attached, durably
     * recorded as CANCELLED. A stale, unknown or terminal id is a no-op.
     *
     * @param id      Operation identifier.
     * @param now_us  Current monotonic instant.
     * @return        true when an active stop was accepted or a queued
     *                cancellation was committed.
     */
    bool stopOperation(irr_operation_id_t id, irr_time_us now_us);
    /* Queued-only primitive. No active-operation fallback, including on races.
     * Success is durable only with an attached store; runtime requires one. */
    bool cancelQueuedOperation(irr_operation_id_t id, irr_time_us now);

    /* Safety-wide abort: cancel every queued operation and abort the active
     * one. This is the explicit STOP_ALL path; the operation never resumes. */
    /**
     * @brief Safety-wide STOP_ALL.
     *
     * Cancels every queued operation and enters the bounded abort sequence for
     * the active one; the operation never resumes.
     *
     * @param now_us  Current monotonic instant.
     */
    void abortAll(irr_time_us now_us);

    /* Legacy spelling of abortAll(). */
    /**
     * @brief Legacy spelling of abortAll().
     * @param now  Current monotonic instant.
     */
    void abort(irr_time_us now);

    /* Report a device reconnection after an abort (clears link only). */
    /**
     * @brief Report a device reconnection.
     * @param serial  Device serial.
     * @param now     Current monotonic instant.
     */
    void reconcileReconnect(uint32_t serial, irr_time_us now);

    /**
     * @brief True while a delivery is active.
     * @return true when active.
     */
    bool active() const { return phase_ != DeliveryPhase::Idle; }
    /**
     * @brief True when the queue is non-empty.
     * @return true when queued work exists.
     */
    bool hasQueuedWork() const { return queue_count_ != 0; }
    /* Waiting work only; the active operation is not a queue slot. */
    size_t pendingCount() const { return queue_count_; }
    /* Pure logical FIFO access. Never expires or dispatches waiting work. */
    const DeliveryRequest *waitingAt(size_t position) const {
        return position < queue_count_ ? &queue_[(queue_head_ + position) % kMaxQueue] : nullptr;
    }
    bool storeFenced() const { return store_fenced_; }
    static constexpr size_t queueCapacity() { return kMaxQueue; }
    /**
     * @brief Current delivery phase.
     * @return Current phase.
     */
    DeliveryPhase phase() const { return phase_; }
    /**
     * @brief Active delivery request.
     * @return Reference to the active request.
     */
    const DeliveryRequest &current() const { return active_; }
    /**
     * @brief Volume accounted for a destination.
     * @param destination  Destination index.
     * @return             Accounted microlitres.
     */
    uint64_t volumeAccounted(int destination) const;

    /* Uncertain isolation (SC70) inhibits the destination and, for a shared
     * hydraulic hazard, every destination on the same PC (F43). */
    /**
     * @brief Inhibit a destination and its shared hydraulic scope.
     *
     * Uncertain isolation inhibits the destination and every destination on
     * the same PC (F43).
     *
     * @param destination  Destination index.
     */
    void inhibitDestination(int destination);
    /**
     * @brief True when a destination is inhibited.
     * @param destination  Destination index.
     * @return             true when inhibited.
     */
    bool isInhibited(int destination) const;
    /* True when any known inhibited destination belongs to this PC. Used at
     * admission so a new destination cannot bypass an inhibited PC scope. */
    /**
     * @brief True when any known inhibited destination belongs to @p pc_serial.
     * @param pc_serial  PC serial.
     * @return           true when the PC scope is inhibited.
     */
    bool pcScopeInhibited(uint32_t pc_serial) const;
    /* Fail closed when the shared hazard scope is unknown (e.g., after restart
     * before PC binding is reconstructed). */
    /**
     * @brief Inhibit every destination (fail closed).
     */
    void inhibitAllDestinations();
    /* Explicit clear after re-arm/reconciliation (F43). */
    /**
     * @brief Clear inhibition for one destination.
     * @param destination  Destination index.
     */
    void clearInhibition(int destination);

    /* Lease margins applied before starting the PC. The communication margin
     * covers the VC-open acknowledgement round-trip so the remaining confirmed
     * lease still exceeds the PC permit plus stop/clock-drift margins. */
    /** @brief Stop margin (1 s). */
    static constexpr irr_time_us kStopMarginUs = 1000000;   /* 1 s */
    /** @brief Clock-drift margin (0.5 s). */
    static constexpr irr_time_us kDriftMarginUs = 500000;   /* 0.5 s */
    /** @brief Communication round-trip margin (1 s). */
    static constexpr irr_time_us kCommMarginUs = 1000000;   /* 1 s */
    /* A STOP command must yield terminal evidence within the stop envelope plus
     * one communication round-trip. Once this expires (or the PC link is lost),
     * isolation proceeds without waiting forever on an unconfirmed pump stop;
     * the outcome remains uncertain. */
    /**
     * @brief Maximum wait for PC terminal evidence after a STOP.
     */
    static constexpr irr_time_us kPcTerminalTimeoutUs =
        kStopMarginUs + kCommMarginUs;
    /* A CLOSE command must yield closed-position confirmation within the VC
     * close-travel window plus one communication round-trip. Once this expires
     * (or the VC link is lost), closure is uncertain: the destination is
     * inhibited and the operation terminates without claiming isolation. */
    /**
     * @brief Maximum wait for VC closed-position confirmation after a CLOSE.
     */
    static constexpr irr_time_us kVcCloseTimeoutUs = kCommMarginUs;

private:
    friend class CcuRuntime;
    enum class FlowQuiet { Pending, Proven, Unknown };
    void noteStopConfirmed(irr_time_us now);
    FlowQuiet observeFlowQuiet(irr_time_us now, const Feedback &fb, bool electrical_confirmed);
    friend class WateringLoop;
    irr_operation_store_t *operationStore() const { return store_; }
    using AdmissionBarrier = bool (*)(void *, const DeliveryRequest &, irr_time_us, uint64_t &);
    void setAdmissionBarrier(AdmissionBarrier fn, void *ctx) { admission_barrier_ = fn; admission_ctx_ = ctx; }
    /**
     * @brief Cancel queued work and abort the active operation.
     * @param now_us  Current monotonic instant.
     */
    void stopForSafety(irr_time_us now_us);
    /**
     * @brief True when the request matches the destination's zone binding.
     * @param request  Delivery request.
     * @return         true when the binding matches.
     */
    bool bindingMatches(const DeliveryRequest &request) const;
    /* Necessary temporal capacity, not a calibrated volume/flow prediction.
     * Hard expiry includes queue/setup/delivery; reserve stop/isolation after it
     * and one full permit before it. Manual work without a window is unchanged. */
    /**
     * @brief Check necessary temporal capacity for a request.
     *
     * This is not a calibrated volume or flow prediction. Hard expiry includes
     * queue/setup/delivery; stop/isolation and one full permit must fit.
     *
     * @param request        Delivery request.
     * @param now            Current monotonic instant.
     * @param include_queue  Whether queued work must also fit.
     * @return               true when the window is feasible.
     */
    bool windowFeasible(const DeliveryRequest &request, irr_time_us now,
                         bool include_queue) const;
    /**
     * @brief Lease duration required for a delivery.
     * @param r  Delivery request.
     * @return   Lease duration in microseconds.
     */
    static irr_time_us leaseFor(const DeliveryRequest &r);
    /**
     * @brief Build a VC-open command and record its lease.
     * @param r    Delivery request.
     * @param now  Current monotonic instant.
     * @return     VC-open command.
     */
    WcCommand openVc(const DeliveryRequest &r, irr_time_us now);
    /**
     * @brief Durably record a dispatch intent when a store is attached.
     * @param phase  Operation phase.
     * @param now    Current monotonic instant.
     * @return       true when recorded (or no store is attached).
     */
    bool recordDispatchIntent(irr_operation_phase_t phase, irr_time_us now);
    /**
     * @brief Durably record a terminal outcome.
     * @param outcome            Outcome.
     * @param now                Current monotonic instant.
     * @param isolation_quality  Achieved isolation quality.
     * @return                   true when recorded (or no store is attached).
     */
    bool recordTerminal(irr_operation_outcome_t outcome, irr_time_us now,
                        uint8_t isolation_quality);
    /**
     * @brief Update the measured volume from feedback.
     * @param fb  Feedback for this tick.
     */
    void noteMeasuredVolume(const Feedback &fb);
    /**
     * @brief Cancel all queued work.
     * @param now  Current monotonic instant.
     */
    void cancelQueued(irr_time_us now);
    /**
     * @brief Durably finish a queued cancellation.
     * @param r    Queued request.
     * @param now  Current monotonic instant.
     * @param reason  Terminal rejection reason; NONE for an explicit stop.
     * @return     true when finished.
     */
    bool finishQueuedCancellation(const DeliveryRequest &r, irr_time_us now,
        irr_operation_rejection_t reason = IRR_OP_REJECT_NONE);
    void expireQueued(irr_time_us now, int64_t civil_epoch_s);
    /**
     * @brief Enter the abort sequence for the active operation.
     */
    void abortActive();
    /**
     * @brief Initialize per-delivery state for a new active request.
     * @param request  Request becoming active.
     */
    void beginActive(const DeliveryRequest &request);
    /**
     * @brief Record the first PC-stop request instant.
     * @param now  Current monotonic instant.
     */
    void notePcStopRequested(irr_time_us now);
    /**
     * @brief True when the PC-stop wait window has elapsed or the link is lost.
     * @param now  Current monotonic instant.
     * @return     true when the wait is exhausted.
     */
    bool pcStopWaitExhausted(irr_time_us now) const;
    /**
     * @brief Record the first VC-close request instant.
     * @param now  Current monotonic instant.
     */
    void noteVcCloseRequested(irr_time_us now);
    /**
     * @brief True when the VC-close wait window has elapsed or the link is lost.
     * @param now  Current monotonic instant.
     * @return     true when the wait is exhausted.
     */
    bool vcCloseWaitExhausted(irr_time_us now) const;
    /* Fail closed for the active PC's shared hydraulic scope when the pump stop
     * was ordered but never confirmed. */
    /**
     * @brief Inhibit the active PC scope when the pump stop is unconfirmed.
     */
    void inhibitUnconfirmedStopScope();

    CommissioningCoordinator &commissioning_; /**< inventory reference */
    DeviceSupervisor &supervisor_;            /**< supervisor reference */

    DeliveryRequest queue_[kMaxQueue]; /**< FIFO queue */
    size_t queue_head_ = 0;            /**< queue head index */
    size_t queue_count_ = 0;           /**< queue length */

    DeliveryRequest active_;           /**< active request */
    DeliveryPhase phase_ = DeliveryPhase::Idle; /**< current phase */
    bool vc_opened_ = false; /**< active delivery opened its VC */
    bool pc_started_ = false; /**< active delivery started its PC */
    irr_operation_id_t next_operation_id_ = 1; /**< monotonic, never reused */
    irr_operation_store_t *store_ = nullptr; /**< attached operation store */
    AdmissionBarrier admission_barrier_ = nullptr;
    void *admission_ctx_ = nullptr;
    bool active_dispatch_intent_ = false; /**< dispatch intent recorded */
    bool active_dose_complete_ = false;   /**< dose completion observed */
    bool active_pc_fault_ = false;       /* fault observed for this operation */
    bool active_stop_confirmed_ = false; /* terminal observed after PcStop */
    bool active_cancel_requested_ = false; /**< cancellation requested */
    bool active_terminal_meter_valid_ = false; /**< terminal meter reading valid */
    bool store_fenced_ = false; /**< admission fenced after a failed commit */
    irr_time_us pc_stop_requested_us_ = IRR_TIME_NEVER; /**< first PC-stop request */
    irr_time_us vc_close_requested_us_ = IRR_TIME_NEVER; /**< first VC-close request */
    uint64_t active_measured_ul_ = 0; /**< highest measured volume */
    bool active_measured_observed_ = false; /**< a measurement was observed */
    bool common_meter_qualified_ = false; /**< explicit commissioning, not sample validity */
    bool flow_observation_configured_ = false;
    irr_time_us flow_quiet_us_ = 0;
    irr_time_us flow_max_age_us_ = 0;
    irr_time_us flow_stop_confirmed_us_ = IRR_TIME_NEVER;
    irr_time_us flow_electrical_confirmed_us_ = IRR_TIME_NEVER;
    irr_time_us flow_last_sampled_us_ = IRR_TIME_NEVER;
    irr_time_us flow_quiet_started_us_ = IRR_TIME_NEVER;
    uint64_t flow_last_pulses_ = 0;
    bool flow_failed_ = false;
    QuiescenceCertificate quiescence_[kMaxPcScopes]{};
    /* Per-PC/domain dispatch high-water marks survive target session changes. */
    struct DispatchedSession {
        uint32_t pc_serial = 0;
        uint64_t domain = 0;
        uint64_t generation = 0;
    } dispatched_sessions_[kMaxPcScopes]{};
    bool bootstrap_history_full_ = false;
    bool quiescence_contradiction_ = false;
    bool admissions_frozen_ = false;
    irr_operation_store_status_t last_admission_status_ = IRR_OPERATION_STORE_ERR_STATE;
    uint8_t active_isolation_quality_ = (uint8_t)IRR_ISOLATION_NONE; /**< achieved isolation */

    uint64_t accounted_ul_[kMaxDestinations] = {0}; /**< accounted volume per destination */
    bool inhibited_[kMaxDestinations] = {false};    /**< inhibition per destination */
    uint32_t pc_of_destination_[kMaxDestinations] = {0}; /**< shared-resource scope */
};

} /* namespace wc */
} /* namespace irr */

#endif /* IRR_CONTROLLERS_WC_CCU_WC_COORDINATOR_H */
