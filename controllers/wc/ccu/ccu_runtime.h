#ifndef IRR_CONTROLLERS_WC_CCU_CCU_RUNTIME_H
#define IRR_CONTROLLERS_WC_CCU_CCU_RUNTIME_H

/*
 * CCU application runtime (S31 Phase C): the portable WC main cycle.
 *
 * Owns the already-tested C++ coordinators (commissioning inventory, device
 * supervisor, watering sequencer, watering loop) and the boot-integrity check
 * list, and exposes one `step()` that advances them on a periodic beat. This is
 * the loop `controllers/wc/ccu/main.c` drives; the bus master (RS-485), network
 * service (lwIP/HTTP) and PSU UART are separate hardware-bound tasks that feed
 * this runtime feedback and apply its returned command.
 *
 * The header is dual C/C++: the C++ class is guarded, and a C bridge (single
 * static instance) is what `main.c` (compiled as C) calls.
 */

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#include "shared/control/clock_authority.h"
#include "shared/data/media.h"

/* Boot-integrity check ids (S14). The durable operation journal is a separate
 * blocking check: identity/config/bus can pass while admission storage is
 * absent, and readiness must not claim otherwise. */
#define IRR_CCU_BOOT_CHECK_IDENTITY 1u
#define IRR_CCU_BOOT_CHECK_CONFIG 2u
#define IRR_CCU_BOOT_CHECK_BUS 3u
#define IRR_CCU_BOOT_CHECK_OPERATION_STORE 4u
#define IRR_CCU_BOOT_CHECK_RECOVERY 5u
#define IRR_CCU_BOOT_CHECK_RUN_GUARD 6u

#ifdef __cplusplus

#include "controllers/wc/ccu/check_coordinator.h"
#include "controllers/wc/ccu/watering_loop.h"
#include "controllers/wc/ccu/wc_coordinator.h"
#include "shared/control/quality.h"
#include "shared/data/operation_store.h"
#include "shared/data/clock_store.h"

namespace irr {
namespace wc {

class CcuRuntime {
public:
    CcuRuntime();
    CcuRuntime(const CcuRuntime &) = delete;
    CcuRuntime &operator=(const CcuRuntime &) = delete;
    CcuRuntime(CcuRuntime &&) = delete;
    CcuRuntime &operator=(CcuRuntime &&) = delete;

    /* Boot-integrity checks: record per-subsystem evidence, then finalize. */
    void recordBootCheck(uint32_t id, bool pass, irr_time_us now_us);
    bool bootReady(irr_time_us now_us);

    /* Trusted durable provisioning input OUTSIDE this replaceable journal.
     * No default, extraction from journal bytes, or replacement in a configured
     * owner. Identical publication is idempotent. */
    bool configureStorageIdentity(const irr_operation_store_identity_t &identity);
    /* Explicit first-run enable intent on a newly provisioned identity-only
     * journal, not automatic startup. Does not bypass hardware/boot checks.
     * Re-enable of an older open run needs a future audited state checkpoint. */
    bool beginControlRun(irr_time_us now_us);
    bool controlSuspended() const {
        return run_revoked_ || irr_operation_store_control_suspended(&operation_store_);
    }

    /* Source/role/phase filter plus operation correlation for PC status. A PC
     * report with no ID or with an ID other than the active operation is
     * rejected. Session/transaction correlation remains a separate concern. */
    bool acceptsStatusFrom(uint32_t address, uint8_t message_type,
                           irr_operation_id_t operation_id =
                               IRR_OPERATION_ID_NONE) const;

    bool configureClock(irr_time_us max_holdover_us, uint64_t max_error_us,
                        int16_t fixed_offset_min);
    bool syncClock(irr_clock_source_t source, const irr_calendar_t &utc,
                   irr_time_us now_us, uint64_t error_us, uint64_t drift_ppm);
    void noteReset(uint32_t boot_id, irr_clock_reset_reason_t reason);
    /* Raw retained context for diagnostics; use clockSnapshot() for owner-level
     * validity, which also includes an attached persistence fence. */
    const irr_clock_authority_t &clock() const { return clock_; }
    /* Optional injected checkpoint region, attached once before clock edits or
     * live work. Caller owns media lifetime and disjoint layout. Recovery restores
     * context only, never a valid UTC sample. An initial attachment is sticky:
     * failed storage cannot silently fall back to volatile calendar authority.
     * No product address/layout, compaction or recovery/re-enable is invented. */
    bool configureClockStore(irr_media_t *media, uint32_t base_off, uint32_t region_size);
    bool clockStoreReady() const { return clock_store_attached_ && clock_store_.ready; }
    bool clockSnapshot(irr_time_us now_us, irr_clock_snapshot_t &out) const;

    /*
     * Attach the durable operation journal and reconcile interrupted work.
     * This restores readable facts, not authority. A fresh explicit run claim
     * and all other boot gates are also required for ordinary admission.
     * Recovered pre-dispatch admissions are cancelled; recovered post-dispatch
     * work is marked uncertain and all destinations remain inhibited. Known
     * retained bindings schedule STOP/CLOSE attempts, not new deliveries or
     * fabricated physical/resource reconciliation. Busy reconfiguration is
     * rejected without dropping the current journal or pending safety work.
     * Independently configured identity and a matching provisioned first record
     * are mandatory. Startup never initializes an empty journal automatically.
     * Idle re-verification of a prior claim revokes it, even for the same media
     * address: backing/context/geometry continuity cannot be inferred from it.
     */
    bool configureOperationStore(irr_media_t *media, uint32_t base_off,
                                 uint32_t region_size, irr_time_us now_us);

    /* True only when a durable journal is attached and recovered. Readiness
     * and new admission fail closed while this is false. */
    bool operationStoreReady() const { return operation_store_.ready; }
    bool recoveryRequired() const {
        return irr_operation_store_recovery_required(&operation_store_);
    }
    /* Pending safety attempts, not proof of physical recovery or a clear gate. */
    bool recoveryCommandsPending() const;
    /* Owner-thread event port for qualified adapters. Recovery ignores the
     * identity-less live Feedback tuple and requires this target correlation.
     * An ACK only advances an attempt; it never clears uncertainty. */
    bool noteRecoveryStatus(uint32_t address, uint8_t message_type,
                             irr_operation_id_t operation_id, bool settled, bool fault);
    /* Command context can be an old recovery operation, not the live queue. */
    const DeliveryRequest &commandRequest() const {
        return recovery_context_ ? recovery_order_ : wc_.current();
    }

    /*
     * Result of an operation-scoped stop request. The distinction matters:
     * acceptance of an asynchronous active stop is not a durable terminal,
     * while a queued cancellation is only reported after its CANCELLED
     * terminal record was committed. CcuRuntime always attaches its store, so
     * the queued result is durable here (unlike a direct no-store coordinator).
     */
    enum class StopOperationResult : uint8_t {
        Rejected = 0,          /* no live match or the cancellation was not durable */
        ActiveStopAccepted = 1,/* bounded stop/isolation requested; terminal pending */
        QueuedCancelled = 2    /* queued entry removed and CANCELLED committed */
    };

    /* Operation-scoped stop, delegated to the coordinator. A rejected queued
     * cancellation may have fenced admission; it never reports completion. */
    StopOperationResult stopOperation(irr_operation_id_t id,
                                      irr_time_us now_us);

    /* Safety-wide STOP_ALL request. Queued cancellations are attempted through
     * the same durable path and the active operation enters the bounded abort
     * sequence. This call reports request dispatch only; the terminal result is
     * committed by later step() calls and is not implied here. */
    void abortAll(irr_time_us now_us);

    /* Advance the watering loop; returns the bus command to apply. */
    WcCommand step(irr_time_us now_us,
                   const WateringCoordinator::Feedback &fb,
                   MoistureSampleFn moisture_fn, void *moisture_ctx);

    CommissioningCoordinator &commissioning() { return cc_; }
    DeviceSupervisor &supervisor() { return sup_; }
    WateringCoordinator &watering() { return wc_; }
    WateringLoop &loop() { return loop_; }
    BootIntegrityCoordinator &boot() { return boot_; }
    const irr_operation_store_t &operationStore() const
    {
        return operation_store_;
    }

private:
    enum class RecoveryPhase : uint8_t { Stop, WaitStop, Close, WaitClose, Attempted };
    struct RecoveryTarget {
        irr_operation_id_t id = IRR_OPERATION_ID_NONE;
        irr_zone_id_t zone_id = IRR_ZONE_ID_NONE;
        irr_operation_binding_t binding{};
        uint64_t requested_ul = 0;
        irr_time_us deadline_us = IRR_TIME_NEVER;
        RecoveryPhase phase = RecoveryPhase::Stop;
        bool acknowledged = false;
    };
    bool recoveryAddressKnown(uint32_t serial, DeviceRole role) const;
    void recoveryContext(uint32_t index);
    WcCommand stepRecovery(irr_time_us now_us);
    CommissioningCoordinator cc_;
    DeviceSupervisor sup_;
    WateringCoordinator wc_;
    WateringLoop loop_;
    BootIntegrityCoordinator boot_;
    irr_clock_authority_t clock_;
    irr_clock_store_t clock_store_{};
    bool clock_store_attached_ = false;
    irr_operation_store_t operation_store_;
    irr_operation_store_identity_t storage_identity_{};
    bool storage_identity_configured_ = false;
    bool run_revoked_ = false;
    RecoveryTarget recovery_targets_[IRR_OPERATION_STORE_SLOTS]{};
    uint32_t recovery_count_ = 0;
    uint32_t recovery_context_index_ = 0;
    irr_time_us recovery_last_us_ = 0;
    DeliveryRequest recovery_order_{};
    bool recovery_context_ = false;
};

} // namespace wc
} // namespace irr

extern "C" {
#endif /* __cplusplus */

/* C bridge for controllers/wc/ccu/main.c (single static instance). */
#define IRR_CCU_WC_NONE 0
#define IRR_CCU_WC_VCOPEN 1
#define IRR_CCU_WC_VCCLOSE 2
#define IRR_CCU_WC_VCRENEW 3
#define IRR_CCU_WC_PCSTART 4
#define IRR_CCU_WC_PCSTOP 5
#define IRR_CCU_WC_PCRENEW 6

/* Return codes for irr_ccu_runtime_stop_operation(). These mirror the
 * coordinator's distinction between an accepted asynchronous active stop and a
 * durably committed queued cancellation. */
#define IRR_CCU_STOP_REJECTED 0
#define IRR_CCU_STOP_ACTIVE_ACCEPTED 1
#define IRR_CCU_STOP_QUEUED_CANCELLED 2

void *irr_ccu_runtime_instance(void);
void irr_ccu_runtime_record_boot(uint32_t id, bool pass, uint64_t now_us);
bool irr_ccu_runtime_boot_ready(uint64_t now_us);

/* Request an operation-scoped stop. Returns IRR_CCU_STOP_*; an active stop is
 * accepted asynchronously and a queued stop is only reported as cancelled
 * after its durable terminal was committed. A now_us outside the valid signed
 * monotonic domain returns IRR_CCU_STOP_REJECTED without changing queue state. */
int irr_ccu_runtime_stop_operation(uint64_t operation_id, uint64_t now_us);

/* Safety-wide STOP_ALL request. Dispatch only: later ticks commit terminals.
 * Invalid timestamps are clamped to the last valid instant so the abort and
 * durable queued cancellations still proceed. */
void irr_ccu_runtime_abort_all(uint64_t now_us);

/* Commissioning bridge: build the device inventory from bus discovery. `role`
 * is 0 = VC, 1 = PC. Returns 1 on success. */
int irr_ccu_runtime_add_device(uint32_t serial, int role, uint32_t address);
int irr_ccu_runtime_bind_destination(uint32_t serial, int destination);
int irr_ccu_runtime_arm(uint32_t serial);
int irr_ccu_runtime_note_link(uint32_t serial, int up, uint64_t now_us);

/* Look up a commissioned device's bus address (0 when unknown). */
uint32_t irr_ccu_runtime_address(uint32_t serial);
bool irr_ccu_runtime_accepts_status_from(uint32_t address, uint8_t message_type,
                                         uint64_t operation_id);

bool irr_ccu_runtime_configure_clock(int64_t max_holdover_us, uint64_t max_error_us,
                                    int16_t fixed_offset_min);
bool irr_ccu_runtime_sync_clock(int source, const irr_calendar_t *utc,
                                uint64_t now_us, uint64_t error_us, uint64_t drift_ppm);
/* Owner-thread ports; unknown reset reasons are reported as UNKNOWN. Neither
 * reset nor checkpoint recovery invents a fresh UTC sample or boot identity. */
void irr_ccu_runtime_note_reset(uint32_t boot_id, int reason);
bool irr_ccu_runtime_clock_snapshot(uint64_t now_us, irr_clock_snapshot_t *out);
bool irr_ccu_runtime_configure_clock_store(irr_media_t *media, uint32_t base_off,
                                           uint32_t region_size);
bool irr_ccu_runtime_clock_store_ready(void);

/* Attach the durable operation journal. Returns false (and keeps runtime
 * dispatch disabled) when the store cannot recover. */
bool irr_ccu_runtime_configure_operation_store(irr_media_t *media,
                                               uint32_t base_off,
                                               uint32_t region_size,
                                               uint64_t now_us);
bool irr_ccu_runtime_configure_storage_identity(const uint8_t *identity, size_t len);
bool irr_ccu_runtime_begin_control_run(uint64_t now_us);
bool irr_ccu_runtime_control_suspended(void);

/* Current durable-store availability (false until a medium is attached and
 * recovered). Boot readiness includes this check. */
bool irr_ccu_runtime_operation_store_ready(void);
/* Separate from readable storage: unresolved history or unavailable journal
 * requires recovery and prevents safe-to-actuate boot readiness. */
bool irr_ccu_runtime_recovery_required(void);
bool irr_ccu_runtime_note_recovery_status(uint32_t address, uint8_t message_type,
                                          uint64_t operation_id, bool settled, bool fault);

/* PC command context, including identified recovery STOP (with zero permit). */
typedef struct {
    uint8_t valve_index; /* 0..3 outlet */
    uint64_t volume_ul;
    uint64_t operation_id; /* durable identity; zero is no active command context */
    int64_t deadline_us; /* absolute completion deadline (CCU local time) */
    int64_t permit_us;   /* absolute permit expiry (CCU local time; the wire
                          * carries only a relative duration) */
    uint32_t renewal_seq; /* PC_RENEW transaction sequence */
} irr_ccu_order_t;

/* Advance one tick; returns IRR_CCU_WC_* and fills *serial / *lease_us (and
 * *order for PC commands; may be NULL). */
int irr_ccu_runtime_tick(uint64_t now_us,
                         bool vc_open_ack, bool vc_closed_ack,
                         bool pc_terminal, bool pc_fault,
                         bool pc_dose_complete,
                         uint64_t pc_dose_ul, uint8_t pc_dose_validity,
                         uint32_t *serial, uint64_t *lease_us,
                         irr_ccu_order_t *order);

#ifdef __cplusplus
}
#endif

#endif /* IRR_CONTROLLERS_WC_CCU_CCU_RUNTIME_H */
