/**
 * @file ccu_runtime.cpp
 * @brief Implementation of the CCU application runtime and its C bridge.
 * @req WC-T-010
 */

#include "controllers/wc/ccu/ccu_runtime.h"
#include <cstring>

#include "shared/comm/link.h"
#include "shared/comm/message.h"

namespace irr {
namespace wc {

/**
 * @brief True when two regions on the same media object overlap.
 * @param a       First media object.
 * @param a_base  First region base offset.
 * @param a_size  First region size.
 * @param b       Second media object.
 * @param b_base  Second region base offset.
 * @param b_size  Second region size.
 * @return        true when the regions alias on the same medium.
 */
static bool regionsOverlap(irr_media_t *a, uint32_t a_base, uint32_t a_size,
                            irr_media_t *b, uint32_t b_base, uint32_t b_size)
{
    return a != nullptr && a == b &&
           static_cast<uint64_t>(a_base) < static_cast<uint64_t>(b_base) + b_size &&
           static_cast<uint64_t>(b_base) < static_cast<uint64_t>(a_base) + a_size;
}

/**
 * @brief Construct the runtime, coordinators, clock and boot checks.
 */
CcuRuntime::CcuRuntime()
    : sup_(cc_), wc_(cc_, sup_), loop_(cc_, sup_, wc_)
{
    irr_clock_init(&clock_);
    /* No medium is attached at construction: admission and irreversible
     * dispatch remain disabled until configureOperationStore() recovers one. */
    irr_operation_store_init(&operation_store_, nullptr, 0u, 0u);
    (void)irr_operation_store_require_identity(&operation_store_, nullptr);
    (void)irr_operation_store_require_run_guard(&operation_store_);
    wc_.attachOperationStore(&operation_store_);
    /* Dependency-ordered boot checks (S14): identity, config, bus, durable
     * operation store. Storage is its own blocking check so an unconfigured
     * journal cannot hide behind a passing identity check.
     * No deadlines: results legitimately arrive after startup/discovery (F09). */
    boot_.addCheck(IRR_CCU_BOOT_CHECK_IDENTITY, -1, true,
                   BootIntegrityCoordinator::kNoDeadline);
    boot_.addCheck(IRR_CCU_BOOT_CHECK_CONFIG, IRR_CCU_BOOT_CHECK_IDENTITY, true,
                   BootIntegrityCoordinator::kNoDeadline);
    boot_.addCheck(IRR_CCU_BOOT_CHECK_BUS, -1, true,
                   BootIntegrityCoordinator::kNoDeadline);
    boot_.addCheck(IRR_CCU_BOOT_CHECK_OPERATION_STORE,
                    IRR_CCU_BOOT_CHECK_IDENTITY, true,
                    BootIntegrityCoordinator::kNoDeadline);
    boot_.addCheck(IRR_CCU_BOOT_CHECK_RECOVERY, IRR_CCU_BOOT_CHECK_OPERATION_STORE,
                    true, BootIntegrityCoordinator::kNoDeadline);
    boot_.addCheck(IRR_CCU_BOOT_CHECK_RUN_GUARD, IRR_CCU_BOOT_CHECK_OPERATION_STORE,
                    true, BootIntegrityCoordinator::kNoDeadline);
    boot_.start();
}

/**
 * @brief Publish the trusted durable storage identity.
 */
bool CcuRuntime::configureStorageIdentity(const irr_operation_store_identity_t &identity)
{
    if (!irr_operation_store_identity_valid(&identity)) return false;
    if (storage_identity_configured_)
        return std::memcmp(storage_identity_.bytes, identity.bytes, sizeof(identity.bytes)) == 0;
    if (wc_.active() || wc_.hasQueuedWork() || recoveryCommandsPending() ||
        operation_store_.journal.media != nullptr) return false;
    storage_identity_ = identity;
    storage_identity_configured_ = true;
    return true;
}

/**
 * @brief Attach and recover the durable operation journal.
 */
bool CcuRuntime::configureOperationStore(irr_media_t *media, uint32_t base_off,
                                          uint32_t region_size,
                                          irr_time_us now_us)
{
    if (wc_.active() || wc_.hasQueuedWork() || recoveryCommandsPending()) return false;
    if (clock_store_attached_ && regionsOverlap(media, base_off, region_size,
            clock_store_.journal.media, clock_store_.journal.base_off,
            clock_store_.journal.region_size)) {
        run_revoked_ = true;
        irr_operation_store_suspend_run(&operation_store_);
        return false;
    }
    if (operation_store_.run_guard_revoked || operation_store_.run_guard_id != 0u ||
        operation_store_.run_guard_owned) {
        run_revoked_ = true;
    }
    recovery_count_ = 0;
    recovery_context_ = false;
    if (!storage_identity_configured_) {
        irr_operation_store_init(&operation_store_, nullptr, 0u, 0u);
        (void)irr_operation_store_require_identity(&operation_store_, nullptr);
        (void)irr_operation_store_require_run_guard(&operation_store_);
        boot_.recordResult(IRR_CCU_BOOT_CHECK_OPERATION_STORE, false, now_us);
        return false;
    }
    if (media == nullptr || region_size == 0u || now_us < 0 ||
        now_us == IRR_TIME_NEVER) {
        /* Fence any previously attached store rather than silently keeping
         * dispatch enabled after a failed reconfiguration. */
        irr_operation_store_init(&operation_store_, nullptr, 0u, 0u);
        (void)irr_operation_store_require_identity(&operation_store_, &storage_identity_);
        (void)irr_operation_store_require_run_guard(&operation_store_);
        boot_.recordResult(IRR_CCU_BOOT_CHECK_OPERATION_STORE, false, now_us);
        return false;
    }
    irr_operation_store_init(&operation_store_, media, base_off, region_size);
    (void)irr_operation_store_require_identity(&operation_store_, &storage_identity_);
    (void)irr_operation_store_require_run_guard(&operation_store_);
    (void)irr_operation_store_recover(&operation_store_);
    if (!operation_store_.ready) {
        boot_.recordResult(IRR_CCU_BOOT_CHECK_OPERATION_STORE, false, now_us);
        return false;
    }

    /* Re-verification cannot prove continuity of mutable media objects. It
     * restores readable facts, never authority from a recovered guard ID. */
    recovery_last_us_ = now_us;
    /* Snapshot before writing classifications: even a failed terminal write
     * must not discard already validated physical targets for safety STOP. */
    for (uint32_t i = 0; i < IRR_OPERATION_STORE_SLOTS; ++i) {
        const irr_operation_store_entry_t &entry = operation_store_.entries[i];
        if (!entry.dispatch_intent || !entry.binding_known ||
            (entry.terminal_committed && !entry.recovery_required)) continue;
        RecoveryTarget &target = recovery_targets_[recovery_count_++];
        target = RecoveryTarget{};
        target.id = entry.view.id;
        target.zone_id = entry.request.zone_id;
        target.binding = entry.binding;
        target.requested_ul = entry.request.requested_volume_ul;
        target.deadline_us = irr_time_add_us(now_us, WateringCoordinator::kPcTerminalTimeoutUs);
        if (target.deadline_us == IRR_TIME_NEVER) target.deadline_us = IRR_TIME_NEVER - 1;
    }

    for (uint32_t i = 0; i < IRR_OPERATION_STORE_SLOTS; i++) {
        const irr_operation_store_entry_t *entry = &operation_store_.entries[i];
        if (entry->view.id == IRR_OPERATION_ID_NONE ||
            entry->terminal_committed) {
            continue;
        }
        irr_operation_result_t result{};
        result.id = entry->view.id;
        result.outcome = entry->dispatch_intent
                             ? IRR_OP_OUTCOME_UNCERTAIN
                             : IRR_OP_OUTCOME_CANCELLED;
        result.rejection = IRR_OP_REJECT_NONE;
        result.isolation_quality = (uint8_t)IRR_ISOLATION_NONE;
        result.finished_us = now_us;
        if (entry->dispatch_intent) {
            /* The journal has no meter or destination evidence, and an
             * interrupted operation may have overrun. Do not substitute the
             * requested volume or zero for unknown volumes. */
            result.common_meter_ul = IRR_OPERATION_VOLUME_UNKNOWN;
            result.estimated_destination_ul = IRR_OPERATION_VOLUME_UNKNOWN;
            result.uncertain_ul = IRR_OPERATION_VOLUME_UNKNOWN;
            /* v1 lacks bindings; v2 retains them but shared-tank reconciliation
             * is still unqualified. Keep the stronger global inhibition until
             * physical state and uncertain water have been reconciled. */
            wc_.inhibitAllDestinations();
        }
        if (irr_operation_store_finish(&operation_store_, &result, nullptr) !=
            IRR_OPERATION_STORE_OK) {
            boot_.recordResult(IRR_CCU_BOOT_CHECK_OPERATION_STORE, false, now_us);
            return false;
        }
    }
    if (recoveryRequired()) wc_.inhibitAllDestinations();
    const bool ready = operation_store_.ready;
    boot_.recordResult(IRR_CCU_BOOT_CHECK_OPERATION_STORE, ready, now_us);
    boot_.recordResult(IRR_CCU_BOOT_CHECK_RECOVERY, !recoveryRequired(), now_us);
    boot_.recordResult(IRR_CCU_BOOT_CHECK_RUN_GUARD, !controlSuspended(), now_us);
    return ready;
}

/**
 * @brief Explicit first-run control enable intent.
 */
bool CcuRuntime::beginControlRun(irr_time_us now_us)
{
    if (now_us < 0 || now_us == IRR_TIME_NEVER || run_revoked_ ||
        operation_store_.run_guard_revoked || wc_.active() || wc_.hasQueuedWork() ||
        recoveryCommandsPending() || recoveryRequired()) return false;
    if (!controlSuspended()) return true;
    if (irr_operation_store_open_run_guard(&operation_store_, now_us, nullptr) !=
        IRR_OPERATION_STORE_OK) return false;
    return true;
}

/**
 * @brief True while recovery still has commands to attempt.
 */
bool CcuRuntime::recoveryCommandsPending() const
{
    for (uint32_t i = 0; i < recovery_count_; ++i)
        if (recovery_targets_[i].phase != RecoveryPhase::Attempted) return true;
    return false;
}

/**
 * @brief True when a serial maps to a known, unique, correctly-roled address.
 */
bool CcuRuntime::recoveryAddressKnown(uint32_t serial, DeviceRole role) const
{
    const DeviceRecord *device = cc_.find(serial);
    if (device == nullptr || device->retired || device->role != role ||
        device->address < IRR_LINK_ADDR_MIN || device->address > IRR_LINK_ADDR_MAX) return false;
    for (size_t i = 0; i < cc_.count(); ++i) {
        const DeviceRecord *other = cc_.at(i);
        if (other->serial != serial && !other->retired && other->address == device->address)
            return false;
    }
    return true;
}

/**
 * @brief Publish a recovery target as the current command context.
 */
void CcuRuntime::recoveryContext(uint32_t index)
{
    const RecoveryTarget &target = recovery_targets_[index];
    recovery_context_ = true;
    recovery_context_index_ = index;
    recovery_order_ = DeliveryRequest{};
    recovery_order_.destination = kNoDestination;
    recovery_order_.zone_id = target.zone_id;
    recovery_order_.operation_id = target.id;
    recovery_order_.pc_serial = target.binding.pc_serial;
    recovery_order_.vc_serial = target.binding.vc_serial;
    recovery_order_.valve_index = target.binding.physical_outlet;
    recovery_order_.volume_ul = target.requested_ul; /* original request, never a receipt */
    recovery_order_.deadline = IRR_TIME_NEVER; /* prior boot's clock is not this clock */
    recovery_order_.pc_permit_us = 0; /* no permission to START/RENEW */
}

/**
 * @brief Match a status message against recovery targets.
 */
bool CcuRuntime::noteRecoveryStatus(uint32_t address, uint8_t message_type,
                                    irr_operation_id_t operation_id, bool settled, bool fault)
{
    bool matched = false;
    for (uint32_t i = 0; i < recovery_count_; ++i) {
        RecoveryTarget &target = recovery_targets_[i];
        const bool pc = message_type == IRR_MSG_PC_STATUS_ACK &&
            target.phase == RecoveryPhase::WaitStop && operation_id == target.id;
        const bool vc = message_type == IRR_MSG_STATUS_ACK &&
            target.phase == RecoveryPhase::WaitClose;
        uint32_t serial = pc ? target.binding.pc_serial : vc ? target.binding.vc_serial : 0u;
        if (serial == 0u || !recoveryAddressKnown(serial, pc ? DeviceRole::Pc : DeviceRole::Vc))
            continue;
        if (cc_.find(serial)->address != address) continue;
        matched = true;
        if (settled && !fault) target.acknowledged = true;
    }
    return matched;
}

/**
 * @brief Advance recovery STOP/CLOSE attempts for retained targets.
 */
WcCommand CcuRuntime::stepRecovery(irr_time_us now_us)
{
    if (now_us < recovery_last_us_ || now_us == IRR_TIME_NEVER) now_us = recovery_last_us_;
    recovery_last_us_ = now_us;
    /* Give every routable PC its STOP before spending time on valve waits.
     * Unknown inventory never invents an address or blocks other known PCs. */
    for (uint32_t i = 0; i < recovery_count_; ++i) {
        RecoveryTarget &target = recovery_targets_[i];
        if (target.phase == RecoveryPhase::Stop &&
            recoveryAddressKnown(target.binding.pc_serial, DeviceRole::Pc)) {
            const bool route_expired = now_us >= target.deadline_us;
            recoveryContext(i);
            target.phase = RecoveryPhase::WaitStop;
            target.acknowledged = false;
            /* A newly discovered late route still gets its safety command,
             * but cannot open another full wait window after route expiry. */
            target.deadline_us = route_expired ? now_us :
                irr_time_add_us(now_us, WateringCoordinator::kPcTerminalTimeoutUs);
            if (target.deadline_us == IRR_TIME_NEVER) target.deadline_us = IRR_TIME_NEVER - 1;
            return WcCommand{WcCmdKind::PcStop, target.binding.pc_serial, 0};
        }
    }
    for (uint32_t i = 0; i < recovery_count_; ++i) {
        RecoveryTarget &target = recovery_targets_[i];
        if ((target.phase == RecoveryPhase::Stop && now_us >= target.deadline_us) ||
            (target.phase == RecoveryPhase::WaitStop &&
             (target.acknowledged || now_us >= target.deadline_us))) {
            target.phase = RecoveryPhase::Close;
            target.acknowledged = false;
            target.deadline_us = irr_time_add_us(now_us, WateringCoordinator::kVcCloseTimeoutUs);
            if (target.deadline_us == IRR_TIME_NEVER) target.deadline_us = IRR_TIME_NEVER - 1;
        }
        if (target.phase == RecoveryPhase::WaitClose &&
            (target.acknowledged || now_us >= target.deadline_us))
            target.phase = RecoveryPhase::Attempted;
        if (target.phase != RecoveryPhase::Close) continue;
        if (target.binding.vc_serial == 0u) {
            target.phase = RecoveryPhase::Attempted;
        } else if (recoveryAddressKnown(target.binding.vc_serial, DeviceRole::Vc)) {
            const bool route_expired = now_us >= target.deadline_us;
            recoveryContext(i);
            target.phase = route_expired ? RecoveryPhase::Attempted : RecoveryPhase::WaitClose;
            target.acknowledged = false;
            if (!route_expired) {
                target.deadline_us = irr_time_add_us(now_us, WateringCoordinator::kVcCloseTimeoutUs);
                if (target.deadline_us == IRR_TIME_NEVER) target.deadline_us = IRR_TIME_NEVER - 1;
            }
            return WcCommand{WcCmdKind::VcClose, target.binding.vc_serial, 0};
        } else if (now_us >= target.deadline_us) {
            target.phase = RecoveryPhase::Attempted;
        }
    }
    return WcCommand{};
}

/**
 * @brief Record one boot-integrity check result.
 */
void CcuRuntime::recordBootCheck(uint32_t id, bool pass, irr_time_us now_us)
{
    boot_.recordResult(id, pass, now_us);
}

/**
 * @brief Derive live storage/gate checks and finalize readiness.
 */
bool CcuRuntime::bootReady(irr_time_us now_us)
{
    /* Derive the storage check from the live store rather than trusting a
     * caller-supplied result: an unrecovered journal must never be reported
     * ready, and a later storage failure must revoke readiness. */
    boot_.recordResult(IRR_CCU_BOOT_CHECK_OPERATION_STORE,
                        operation_store_.ready, now_us);
    boot_.recordResult(IRR_CCU_BOOT_CHECK_RECOVERY, !recoveryRequired(), now_us);
    boot_.recordResult(IRR_CCU_BOOT_CHECK_RUN_GUARD, !controlSuspended(), now_us);
    return boot_.finalize(now_us);
}

/**
 * @brief Configure clock authority limits and fixed offset.
 */
bool CcuRuntime::configureClock(irr_time_us max_holdover_us, uint64_t max_error_us,
                                int16_t fixed_offset_min)
{
    irr_clock_authority_t candidate = clock_;
    if (!irr_clock_set_limits(&candidate, max_holdover_us, max_error_us) ||
        !irr_clock_set_fixed_offset(&candidate, fixed_offset_min)) {
        return false;
    }
    if (clock_store_attached_) {
        if (!clock_store_.ready) return false;
        if (candidate.generation != clock_.generation &&
            !irr_clock_store_save(&clock_store_, &candidate)) {
            clock_store_.ready = false;
            return false;
        }
    }
    clock_ = candidate;
    return true;
}

/**
 * @brief Apply a UTC time sample from the given source.
 */
bool CcuRuntime::syncClock(irr_clock_source_t source, const irr_calendar_t &utc,
                           irr_time_us now_us, uint64_t error_us, uint64_t drift_ppm)
{
    irr_clock_authority_t candidate = clock_;
    if (!irr_clock_set_utc(&candidate, source, &utc, now_us, error_us, drift_ppm))
        return false;
    if (clock_store_attached_ && !irr_clock_store_save(&clock_store_, &candidate)) {
        clock_store_.ready = false;
        return false;
    }
    clock_ = candidate;
    return true;
}

/**
 * @brief Attach the optional clock checkpoint region once.
 */
bool CcuRuntime::configureClockStore(irr_media_t *media, uint32_t base_off,
                                     uint32_t region_size)
{
    if (clock_store_attached_ || clock_.generation != 0u || wc_.active() ||
        wc_.hasQueuedWork() || recoveryCommandsPending()) return false;
    clock_store_attached_ = true;
    irr_clock_store_init(&clock_store_, media, base_off, region_size);
    if (regionsOverlap(media, base_off, region_size, operation_store_.journal.media,
            operation_store_.journal.base_off, operation_store_.journal.region_size))
        return false;
    bool has_checkpoint = false;
    return irr_clock_store_recover(&clock_store_, &clock_, &has_checkpoint);
}

/**
 * @brief Produce an owner-level clock snapshot.
 */
bool CcuRuntime::clockSnapshot(irr_time_us now_us, irr_clock_snapshot_t &out) const
{
    irr_clock_snapshot_t snapshot;
    if (!irr_clock_snapshot(&clock_, now_us, &snapshot)) return false;
    if (clock_store_attached_ && !clock_store_.ready) {
        snapshot.valid = false;
        snapshot.utc = {};
        snapshot.local = {};
    }
    out = snapshot;
    return true;
}

/**
 * @brief Record a platform reset and invalidate clock context.
 */
void CcuRuntime::noteReset(uint32_t boot_id, irr_clock_reset_reason_t reason)
{
    /* An initial platform report on an unclaimed factory asset is not an
     * operator ABORT. Any existing claim/open guard or revocation still fences. */
    if (run_revoked_ || operation_store_.run_guard_revoked ||
        operation_store_.run_guard_owned || operation_store_.run_guard_id != 0u) {
        run_revoked_ = true;
        irr_operation_store_suspend_run(&operation_store_);
    }
    irr_clock_note_reset(&clock_, boot_id, reason);
    /* Invalidation is immediate even when context persistence fails. */
    if (clock_store_attached_ && !irr_clock_store_save(&clock_store_, &clock_))
        clock_store_.ready = false;
}

/**
 * @brief Apply source/role/phase filtering and operation correlation.
 */
bool CcuRuntime::acceptsStatusFrom(uint32_t address, uint8_t message_type,
                                   irr_operation_id_t operation_id) const
{
    if (address < IRR_LINK_ADDR_MIN || address > IRR_LINK_ADDR_MAX) {
        return false;
    }
    if (recovery_context_) {
        const RecoveryTarget &target = recovery_targets_[recovery_context_index_];
        const bool pc = message_type == IRR_MSG_PC_STATUS_ACK &&
            target.phase == RecoveryPhase::WaitStop && operation_id == target.id;
        const bool vc = message_type == IRR_MSG_STATUS_ACK &&
            target.phase == RecoveryPhase::WaitClose;
        uint32_t serial = pc ? target.binding.pc_serial : vc ? target.binding.vc_serial : 0u;
        const DeviceRecord *device = cc_.find(serial);
        return serial != 0u && recoveryAddressKnown(serial, pc ? DeviceRole::Pc : DeviceRole::Vc) &&
            device->address == address;
    }
    const DeliveryRequest &r = wc_.current();
    const DeliveryPhase phase = wc_.phase();
    uint32_t serial = 0;
    DeviceRole role;
    if (message_type == IRR_MSG_STATUS_ACK &&
        (phase == DeliveryPhase::AwaitVcAck || phase == DeliveryPhase::Delivering ||
         phase == DeliveryPhase::StopRequested || phase == DeliveryPhase::Isolating ||
         phase == DeliveryPhase::Aborting || phase == DeliveryPhase::Aborted)) {
        serial = r.vc_serial;
        role = DeviceRole::Vc;
    } else if (message_type == IRR_MSG_PC_STATUS_ACK &&
               (phase == DeliveryPhase::Delivering ||
                phase == DeliveryPhase::StopRequested ||
                phase == DeliveryPhase::Isolating ||
                phase == DeliveryPhase::Aborting ||
                phase == DeliveryPhase::Aborted)) {
        /* PC status is accepted only for the operation it names. An absent or
         * stale ID must never terminate or complete the current operation. */
        if (!irr_operation_id_valid(operation_id) ||
            operation_id != r.operation_id) {
            return false;
        }
        serial = r.pc_serial;
        role = DeviceRole::Pc;
    } else {
        return false;
    }
    const DeviceRecord *device = cc_.find(serial);
    return serial != 0 && device != nullptr && device->role == role &&
           device->address == address;
}

/**
 * @brief Stop the operation identified by @p id.
 */
CcuRuntime::StopOperationResult
CcuRuntime::stopOperation(irr_operation_id_t id, irr_time_us now_us)
{
    /* The coordinator's bool means "accepted" for an active operation and
     * "durably cancelled" for a queued one. Classify the live target before
     * delegating so the two meanings are not conflated by the runtime bridge. */
    const DeliveryPhase phase = wc_.phase();
    const bool active_match =
        phase != DeliveryPhase::Idle && phase != DeliveryPhase::Done &&
        wc_.current().operation_id == id;
    if (!wc_.stopOperation(id, now_us)) {
        return StopOperationResult::Rejected;
    }
    return active_match ? StopOperationResult::ActiveStopAccepted
                        : StopOperationResult::QueuedCancelled;
}

/**
 * @brief Request safety-wide STOP_ALL dispatch.
 */
void CcuRuntime::abortAll(irr_time_us now_us)
{
    run_revoked_ = true;
    /* A request, not a terminal claim: queued cancellations still go through
     * the durable store path and the active stop completes on later steps. */
    wc_.abortAll(now_us);
}

/**
 * @brief Advance the watering loop by one tick.
 */
WcCommand CcuRuntime::step(irr_time_us now_us,
                           const WateringCoordinator::Feedback &fb,
                           MoistureSampleFn moisture_fn, void *moisture_ctx)
{
    loop_.trackPending(now_us);
    if (recoveryCommandsPending()) {
        wc_.stopForSafety(now_us);
        if (!wc_.active()) return stepRecovery(now_us);
    }
    recovery_context_ = false;
    /* Readiness gates admission, not stop/isolation of an active delivery. */
    if (!bootReady(now_us)) {
        wc_.stopForSafety(now_us); /* queued admissions also need cancellation */
        return wc_.step(now_us, fb);
    }
    irr_calendar_t local;
    if ((clock_store_attached_ && !clock_store_.ready) ||
        !irr_clock_local_now(&clock_, now_us, &local)) {
        /* No invented epoch: manual operations and active safety work retain
         * their monotonic deadlines, but no calendar policy is evaluated. */
        return wc_.step(now_us, fb);
    }
    int64_t epoch_s = irr_calendar_to_epoch(&local);
    return loop_.step(now_us, epoch_s, fb, moisture_fn, moisture_ctx);
}

} // namespace wc
} // namespace irr

/* ---- C bridge: single static instance, no heap ---- */

/* Single static runtime instance behind the C bridge. */
static irr::wc::CcuRuntime g_ccu_runtime;

/* Reject timestamps that cannot fit the signed monotonic domain. Safety STOP
 * uses the last valid instant instead of failing, so an invalid caller time
 * cannot suppress an abort or make a queued cancellation non-durable. */
/**
 * @brief True when a caller timestamp fits the signed monotonic domain.
 * @param now_us  Caller timestamp.
 * @return        true when representable.
 */
static bool ccu_bridge_time_valid(uint64_t now_us)
{
    return now_us < (uint64_t)IRR_TIME_NEVER;
}

/**
 * @brief Clamp a caller timestamp to the last valid monotonic instant.
 * @param now_us  Caller timestamp.
 * @return        Valid monotonic instant.
 */
static irr_time_us ccu_bridge_safe_now(uint64_t now_us)
{
    return ccu_bridge_time_valid(now_us)
               ? (irr_time_us)now_us
               : (irr_time_us)(IRR_TIME_NEVER - 1);
}

extern "C" {

/**
 * @brief Opaque runtime instance pointer.
 */
void *irr_ccu_runtime_instance(void)
{
    return &g_ccu_runtime;
}

/**
 * @brief Record a boot-integrity check result.
 */
void irr_ccu_runtime_record_boot(uint32_t id, bool pass, uint64_t now_us)
{
    g_ccu_runtime.recordBootCheck(id, pass, (irr_time_us)now_us);
}

/**
 * @brief Finalize and report boot readiness.
 */
bool irr_ccu_runtime_boot_ready(uint64_t now_us)
{
    return g_ccu_runtime.bootReady((irr_time_us)now_us);
}

/**
 * @brief Request an operation-scoped stop.
 */
int irr_ccu_runtime_stop_operation(uint64_t operation_id, uint64_t now_us)
{
    if (!ccu_bridge_time_valid(now_us)) {
        /* Do not narrow an out-of-domain timestamp or touch queue state. */
        return IRR_CCU_STOP_REJECTED;
    }
    switch (g_ccu_runtime.stopOperation((irr_operation_id_t)operation_id,
                                        (irr_time_us)now_us)) {
    case irr::wc::CcuRuntime::StopOperationResult::ActiveStopAccepted:
        return IRR_CCU_STOP_ACTIVE_ACCEPTED;
    case irr::wc::CcuRuntime::StopOperationResult::QueuedCancelled:
        return IRR_CCU_STOP_QUEUED_CANCELLED;
    case irr::wc::CcuRuntime::StopOperationResult::Rejected:
    default:
        return IRR_CCU_STOP_REJECTED;
    }
}

/**
 * @brief Request safety-wide STOP_ALL, clamping invalid timestamps.
 */
void irr_ccu_runtime_abort_all(uint64_t now_us)
{
    /* Safety path: an invalid timestamp is clamped, never treated as a reason
     * to leave active work running or queued work eligible. */
    g_ccu_runtime.abortAll(ccu_bridge_safe_now(now_us));
}

/**
 * @brief Add a discovered device to the inventory.
 */
int irr_ccu_runtime_add_device(uint32_t serial, int role, uint32_t address)
{
    if (serial == 0 || (role != 0 && role != 1) ||
        address < IRR_LINK_ADDR_MIN || address > IRR_LINK_ADDR_MAX) {
        return 0;
    }
    irr::wc::DeviceRole r = (role == 1) ? irr::wc::DeviceRole::Pc
                                        : irr::wc::DeviceRole::Vc;
    return g_ccu_runtime.commissioning().addDevice(serial, r, address) ? 1 : 0;
}

/**
 * @brief Bind a device to a destination.
 */
int irr_ccu_runtime_bind_destination(uint32_t serial, int destination)
{
    return g_ccu_runtime.commissioning().bindDestination(serial, destination)
               ? 1
               : 0;
}

/**
 * @brief Arm a commissioned device.
 */
int irr_ccu_runtime_arm(uint32_t serial)
{
    return g_ccu_runtime.commissioning().arm(serial) ? 1 : 0;
}

/**
 * @brief Report link state for a device.
 */
int irr_ccu_runtime_note_link(uint32_t serial, int up, uint64_t now_us)
{
    g_ccu_runtime.supervisor().noteLink(serial, up != 0, (irr_time_us)now_us);
    return 1;
}

/**
 * @brief Look up a commissioned device's bus address.
 */
uint32_t irr_ccu_runtime_address(uint32_t serial)
{
    irr::wc::DeviceRecord *d = g_ccu_runtime.commissioning().find(serial);
    return (d != nullptr) ? d->address : 0u;
}

/**
 * @brief Check whether a status message may be accepted.
 */
bool irr_ccu_runtime_accepts_status_from(uint32_t address, uint8_t message_type,
                                         uint64_t operation_id)
{
    return g_ccu_runtime.acceptsStatusFrom(
        address, message_type, (irr_operation_id_t)operation_id);
}

/**
 * @brief Configure clock authority limits and offset.
 */
bool irr_ccu_runtime_configure_clock(int64_t max_holdover_us, uint64_t max_error_us,
                                    int16_t fixed_offset_min)
{
    return g_ccu_runtime.configureClock(max_holdover_us, max_error_us, fixed_offset_min);
}

/**
 * @brief Apply a UTC time sample.
 */
bool irr_ccu_runtime_sync_clock(int source, const irr_calendar_t *utc,
                               uint64_t now_us, uint64_t error_us, uint64_t drift_ppm)
{
    if (utc == nullptr || now_us >= static_cast<uint64_t>(IRR_TIME_NEVER) ||
        (source != IRR_CLOCK_SRC_RTC && source != IRR_CLOCK_SRC_NTP &&
         source != IRR_CLOCK_SRC_MANUAL)) {
        return false;
    }
    return g_ccu_runtime.syncClock(static_cast<irr_clock_source_t>(source), *utc,
                                  static_cast<irr_time_us>(now_us), error_us, drift_ppm);
}

/**
 * @brief Record a platform reset.
 */
void irr_ccu_runtime_note_reset(uint32_t boot_id, int reason)
{
    irr_clock_reset_reason_t reset = IRR_CLOCK_RST_UNKNOWN;
    if (reason >= IRR_CLOCK_RST_UNKNOWN && reason <= IRR_CLOCK_RST_SOFTWARE)
        reset = static_cast<irr_clock_reset_reason_t>(reason);
    g_ccu_runtime.noteReset(boot_id, reset);
}

/**
 * @brief Produce an owner-level clock snapshot.
 */
bool irr_ccu_runtime_clock_snapshot(uint64_t now_us, irr_clock_snapshot_t *out)
{
    return out != nullptr && ccu_bridge_time_valid(now_us) &&
           g_ccu_runtime.clockSnapshot(static_cast<irr_time_us>(now_us), *out);
}

/**
 * @brief Attach the optional clock checkpoint region.
 */
bool irr_ccu_runtime_configure_clock_store(irr_media_t *media, uint32_t base_off,
                                           uint32_t region_size)
{
    return g_ccu_runtime.configureClockStore(media, base_off, region_size);
}

/**
 * @brief True when the clock store is attached and ready.
 */
bool irr_ccu_runtime_clock_store_ready(void)
{
    return g_ccu_runtime.clockStoreReady();
}

/**
 * @brief Attach the durable operation journal.
 */
bool irr_ccu_runtime_configure_operation_store(irr_media_t *media,
                                               uint32_t base_off,
                                               uint32_t region_size,
                                               uint64_t now_us)
{
    if (now_us >= static_cast<uint64_t>(IRR_TIME_NEVER)) {
        return g_ccu_runtime.configureOperationStore(media, base_off, region_size, IRR_TIME_NEVER);
    }
    return g_ccu_runtime.configureOperationStore(
        media, base_off, region_size, static_cast<irr_time_us>(now_us));
}

/**
 * @brief Publish the trusted storage identity.
 */
bool irr_ccu_runtime_configure_storage_identity(const uint8_t *identity, size_t len)
{
    if (identity == nullptr || len != IRR_OPERATION_STORE_IDENTITY_BYTES) return false;
    irr_operation_store_identity_t supplied;
    std::memcpy(supplied.bytes, identity, sizeof(supplied.bytes));
    return g_ccu_runtime.configureStorageIdentity(supplied);
}

/**
 * @brief True when the durable operation store is available.
 */
bool irr_ccu_runtime_operation_store_ready(void)
{
    return g_ccu_runtime.operationStoreReady();
}

/**
 * @brief Explicit first-run control enable intent.
 */
bool irr_ccu_runtime_begin_control_run(uint64_t now_us)
{
    return ccu_bridge_time_valid(now_us) && g_ccu_runtime.beginControlRun((irr_time_us)now_us);
}

/**
 * @brief True when control is suspended.
 */
bool irr_ccu_runtime_control_suspended(void)
{
    return g_ccu_runtime.controlSuspended();
}

/**
 * @brief True when interrupted work requires recovery.
 */
bool irr_ccu_runtime_recovery_required(void)
{
    return g_ccu_runtime.recoveryRequired();
}

/**
 * @brief Report a recovery-target status.
 */
bool irr_ccu_runtime_note_recovery_status(uint32_t address, uint8_t message_type,
                                          uint64_t operation_id, bool settled, bool fault)
{
    return g_ccu_runtime.noteRecoveryStatus(address, message_type,
                                            operation_id, settled, fault);
}

/**
 * @brief Advance the runtime by one tick and report the bus command.
 */
int irr_ccu_runtime_tick(uint64_t now_us,
                         bool vc_open_ack, bool vc_closed_ack,
                         bool pc_terminal, bool pc_fault,
                         bool pc_dose_complete,
                         uint64_t pc_dose_ul, uint8_t pc_dose_validity,
                         uint32_t *serial, uint64_t *lease_us,
                         irr_ccu_order_t *order)
{
    irr::wc::WateringCoordinator::Feedback fb;
    fb.vc_open_ack = vc_open_ack;
    fb.vc_closed_ack = vc_closed_ack;
    fb.pc_terminal = pc_terminal;
    fb.pc_fault = pc_fault;
    fb.pc_dose_complete = pc_dose_complete;
    fb.pc_dose_ul = pc_dose_ul;
    fb.pc_dose_validity = (pc_dose_validity <= (uint8_t)IRR_VALIDITY_UNKNOWN)
                              ? (irr_validity_t)pc_dose_validity
                              : IRR_VALIDITY_INVALID;

    irr::wc::WcCommand cmd =
        g_ccu_runtime.step((irr_time_us)now_us, fb, nullptr, nullptr);

    if (serial != NULL) {
        *serial = cmd.serial;
    }
    if (lease_us != NULL) {
        *lease_us = (uint64_t)cmd.lease_us;
    }
    if (order != NULL) {
        const irr::wc::DeliveryRequest &r = g_ccu_runtime.commandRequest();
        order->valve_index = r.valve_index;
        order->volume_ul = r.volume_ul;
        order->operation_id = (uint64_t)r.operation_id;
        order->deadline_us = (int64_t)r.deadline;
        order->permit_us = r.pc_permit_us > 0
            ? irr_time_add_us(ccu_bridge_safe_now(now_us), r.pc_permit_us) : 0;
        order->renewal_seq = cmd.renewal_seq;
    }

    switch (cmd.kind) {
    case irr::wc::WcCmdKind::VcOpen:
        return IRR_CCU_WC_VCOPEN;
    case irr::wc::WcCmdKind::VcClose:
        return IRR_CCU_WC_VCCLOSE;
    case irr::wc::WcCmdKind::VcRenew:
        return IRR_CCU_WC_VCRENEW;
    case irr::wc::WcCmdKind::PcStart:
        return IRR_CCU_WC_PCSTART;
    case irr::wc::WcCmdKind::PcStop:
        return IRR_CCU_WC_PCSTOP;
    case irr::wc::WcCmdKind::PcRenew:
        return IRR_CCU_WC_PCRENEW;
    case irr::wc::WcCmdKind::None:
    default:
        return IRR_CCU_WC_NONE;
    }
}

} // extern "C"
