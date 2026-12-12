#ifndef IRR_CONTROLLERS_WC_CCU_WATERING_LOOP_H
#define IRR_CONTROLLERS_WC_CCU_WATERING_LOOP_H

/**
 * @file watering_loop.h
 * @brief End-to-end watering loop that ties decision primitives to the
 *        delivery sequencer.
 * @req WC-T-008
 *
 * Uses bounded member state only: no heap, no exceptions, no RTTI, no static
 * locals. The same class runs on host tests and on the CCU target.
 */

/*
 * End-to-end watering loop (S13 integration), C++17 WC class.
 *
 * Ties the decision primitives (recurrence scheduler, moisture campaign) and
 * the manual one-shot request path to the WateringCoordinator delivery
 * sequencer. Each plan entry is OFF, schedule-driven or moisture-driven. A
 * recurrence in moisture mode gates eligibility only, never a second dose.
 * The loop evaluates due occurrences or dry-soil doses on every step,
 * durably claims/records them at the admission barrier before ADMIT, and then
 * advances the coordinator so the real PC/VC cores execute the ordered dose.
 * A crash or failed ADMIT after the claim conservatively excludes that work.
 *
 * Bounded member state only: no heap, no exceptions, no RTTI, no static
 * locals. The same class runs on host (tests/scenarios) and target (CCU).
 */

#include <stddef.h>
#include <stdint.h>

#include "controllers/wc/ccu/wc_coordinator.h"
#include "shared/control/moisture.h"
#include "shared/control/scheduler.h"

namespace irr {
namespace wc {

/* Bound single-channel soil source, independent of the watering VC. Preserve
 * its local capture timestamp/quality; reading a cache is not a new sample.
 * Missing/unsupported bindings must not return another zone's reading. */
/**
 * @brief Bound single-channel soil sampling callback.
 *
 * The callback must preserve the sample's local capture timestamp and quality;
 * reading a cache is not a new sample. A missing or unsupported binding must
 * not return another zone's reading.
 *
 * @param ctx            Caller context.
 * @param sensor_serial  Explicit soil-sensor serial.
 * @param now_us         Current monotonic instant.
 * @param out            Receives the telemetry sample.
 */
typedef void (*MoistureSampleFn)(void *ctx, uint32_t sensor_serial,
                                 irr_time_us now_us, irr_telemetry_t *out);

/**
 * @brief One plan entry for an irrigation destination.
 */
struct WateringEntry {
    irr_zone_id_t zone_id = IRR_ZONE_ID_NONE; /**< stable typed owner identity */
    uint32_t config_revision = 0; /**< revision carried into admission */
    irr_network_type_t network = IRR_NETWORK_PYRAMID; /**< commissioned shape */
    uint64_t volume_limit_ul = UINT64_MAX; /**< configured request ceiling */
    int destination = -1;        /**< destination index */
    uint32_t vc_serial = 0;      /**< destination VC serial, 0 for a VC-less line */
    uint32_t pc_serial = 0;      /**< PC serial */
    uint8_t valve_index = 0;      /**< PC outlet (0..3) for this entry's line */
    uint64_t volume_ul = 0;      /**< schedule dose (and manual dose) */
    irr_time_us deadline_us = 0; /**< per-delivery absolute deadline (delta) */
    irr_time_us permit_us = 0;   /**< PC permit (delta) */

    irr_recurrence_t schedule{}; /**< recurrence configuration */
    bool schedule_enabled = false; /**< moisture mode: eligibility gate only */

    irr_moisture_config_t moisture{}; /**< moisture policy configuration */
    bool moisture_enabled = false; /**< selects moisture instead of schedule */
    uint32_t moisture_sensor_serial = 0; /**< explicit soil source; 0 = unbound */
    bool enabled = true; /**< zone OFF gate, independent of retained policy */
};

/* Stable identity in the scheduler's local civil timeline, not a UTC instant
 * or a configuration revision. Dose/revision edits do not create occurrences. */
struct ScheduledOccurrenceIdentity {
    irr_zone_id_t zone_id = IRR_ZONE_ID_NONE;
    int64_t local_civil_open_epoch_s = -1;
};

/**
 * @brief End-to-end watering loop over a bounded plan of destinations.
 *
 * Evaluates due schedule occurrences and dry-soil doses on each step, enqueues
 * their deliveries, and advances the WateringCoordinator so the PC/VC cores
 * execute the ordered dose.
 */
class WateringLoop {
public:
    /* One plan entry per irrigation destination: up to 32 VCs plus 4 VC-less
     * lines (D9/D10). Bounded static arrays only. */
    /** @brief Maximum number of plan entries. */
    static constexpr size_t kMaxEntries = 36;
    static constexpr uint8_t kPolicyV1Bytes = 80;
    static constexpr uint8_t kPolicyV2Bytes = 98;
    static constexpr uint8_t kPolicyV3Bytes = 105;
    static constexpr uint8_t kPolicyV4Bytes = 113;
    /* Explicit "no authoritative civil time" marker. Never substitute
     * monotonic time or boot uptime for a civil epoch. */
    static constexpr int64_t kCivilEpochUnavailable = -1;

    /* Validation-only maintenance context; entries are normalized projections.
     * Callback treats ctx as const, rejects apply=true and count > kMaxEntries,
     * and never restores runtime authority or expires retained evidence. */
    struct PolicyValidationWorkspace {
        uint32_t count = 0;
        WateringEntry entries[kMaxEntries]{};
    };
    static irr_operation_store_policy_fn policyValidationCodec() noexcept;
    static bool checkpointPolicyValid(const irr_operation_store_t &store,
                                     const PolicyValidationWorkspace &workspace);

    /**
     * @brief Construct a loop over the given coordinators.
     *
     * The referenced coordinators must outlive this object.
     *
     * @param cc   Commissioning inventory.
     * @param sup  Device supervisor.
     * @param wc   Delivery sequencer.
     */
    WateringLoop(CommissioningCoordinator &cc, DeviceSupervisor &sup,
                 WateringCoordinator &wc);

    /**
     * @brief Add a plan entry.
     * @param e  Entry to add.
     * @return   false when the plan is full, the destination collides with an
     *           existing entry, or a selected recurrence/moisture config is
     *           invalid.
     */
    bool addEntry(const WateringEntry &e);

    /* Owner transaction: prepare is side-effect-free, publication cannot fail.
     * A null entry prepares deletion. The owner serializes prepare/commit/apply. */
    bool prepareConfiguration(irr_zone_id_t id, const WateringEntry *entry,
                              irr_time_us now_us);
    void applyPreparedConfiguration();
    void discardPreparedConfiguration() { prepared_ = false; }

    /**
     * @brief Maintain admitted moisture work independently of calendar
     *        eligibility.
     *
     * Call before advancing the coordinator on paths that bypass policy step.
     * Only the admitted operation's Done releases pending work, at a valid
     * time.
     *
     * @param now_us  Current monotonic instant.
     */
    void trackPending(irr_time_us now_us);

    /**
     * @brief Advance one step.
     *
     * Evaluates due schedule occurrences and dry-soil doses, enqueues their
     * deliveries, then steps the coordinator.
     *
     * @param now_us       Current monotonic instant.
     * @param epoch_s      Current authoritative local civil epoch seconds.
     * @param fb           Coordinator feedback for this tick.
     * @param moisture_fn  Soil sampling callback; may be null when no entry is
     *                     moisture-driven.
     * @param moisture_ctx Context passed to @p moisture_fn.
     * @return             Command to apply to the actuator cores.
     */
    WcCommand step(irr_time_us now_us, int64_t epoch_s,
                   const WateringCoordinator::Feedback &fb,
                    MoistureSampleFn moisture_fn, void *moisture_ctx);

    /**
     * @brief Queue a manual one-shot delivery (bypasses schedule/moisture).
     * @param destination  Destination index.
     * @param vc_serial    VC serial, 0 for a VC-less line.
     * @param pc_serial    PC serial.
     * @param valve_index  PC outlet (0..3).
     * @param volume_ul    Requested volume in microlitres.
     * @param deadline_us  Absolute delivery deadline.
     * @param permit_us    PC permit duration.
     * @param now_us       Current monotonic instant.
     * @return             true when the delivery was admitted.
     */
    bool manualDeliver(int destination, uint32_t vc_serial, uint32_t pc_serial,
                       uint8_t valve_index, uint64_t volume_ul,
                       irr_time_us deadline_us, irr_time_us permit_us,
                       irr_time_us now_us);

    /**
     * @brief Number of plan entries.
     * @return Entry count.
     */
    size_t entryCount() const { return count_; }
    /**
     * @brief Access a plan entry by index.
     * @param i  Entry index.
     * @return   Reference to the entry.
     */
    const WateringEntry &entry(size_t i) const { return entries_[i]; }
    /**
     * @brief True while the coordinator has an active delivery.
     * @return true when busy.
     */
    bool busy() const { return wc_.active(); }
    /**
     * @brief Volume accounted for a destination.
     * @param destination  Destination index.
     * @return             Accounted microlitres.
     */
    uint64_t accounted(int destination) const
    {
        return wc_.volumeAccounted(destination);
    }
    /**
     * @brief Number of schedule occurrences claimed so far.
     * @return Claim count.
     */
    uint32_t schedulesClaimed() const { return schedules_claimed_; }
    /**
     * @brief Number of moisture doses released so far.
     * @return Dose count.
     */
    uint32_t dosesReleased() const { return doses_released_; }
    /* Read-only, claim/watermark-aware recurrence preview for schedule policy.
     * No delivery/arming/budget permission is implied. Moisture gates are not
     * scheduled doses and return false, as do invalid indices/pending scans. */
    /**
     * @brief Read-only, claim/watermark-aware recurrence preview.
     *
     * No delivery, arming, or budget permission is implied. Moisture gates are
     * not scheduled doses; invalid indices and pending scans return false.
     *
     * @param index             Plan entry index.
     * @param from_epoch        Preview start in epoch seconds.
     * @param occurrence_epoch  Receives the occurrence epoch, or NULL.
     * @param window_close      Receives the window-close epoch, or NULL.
     * @return                  true when a scheduled occurrence is available.
     */
    bool nextScheduledOccurrence(size_t index, int64_t from_epoch,
                                   int64_t *occurrence_epoch, int64_t *window_close) const;

    /* Owner-thread bounded policy ports, not a durable config transaction.
     * Only moisture parameters can change here; bindings/policy/recurrence are
     * not rebuilt. Admitted work blocks edits/rearm; restrictions survive saves. */
    /**
     * @brief Change an entry's moisture parameters.
     *
     * Owner-thread bounded policy port, not a durable config transaction. Only
     * moisture parameters can change; bindings, policy and recurrence are not
     * rebuilt. Admitted work blocks the edit.
     *
     * @param index   Plan entry index.
     * @param cfg     New moisture configuration.
     * @param now_us  Current monotonic instant.
     * @return        true when the configuration was accepted.
     */
    bool reconfigureMoisture(size_t index, const irr_moisture_config_t &cfg,
                              irr_time_us now_us);
    /**
     * @brief Re-arm moisture policy for an entry.
     * @param index   Plan entry index.
     * @param now_us  Current monotonic instant.
     * @return        true when re-armed.
     */
    bool rearmMoisture(size_t index, irr_time_us now_us);
    /**
     * @brief Read an entry's moisture state.
     * @param index  Plan entry index.
     * @param out    Receives the state.
     * @return       true when the index selects a moisture-enabled entry.
     */
    bool moistureState(size_t index, irr_moisture_t &out) const;
    /* Same-journal policy codec and replay, serialized by the runtime owner. */
    static bool policyRecord(void *ctx, const uint8_t *bytes, uint8_t len, bool apply);
    bool policyReady() const { return policy_ready_; }
    bool flushCleanPolicy(irr_time_us now_us, uint8_t digest[32]);
    bool retainedPolicyDigest(uint8_t digest[32]) const;
    bool pendingPolicy() const;
    /* Suspend suggestions/admissions without discarding policy evidence or
     * interrupting active monotonic stop/isolation and pending-result tracking. */
    /**
     * @brief Enable or suspend automatic suggestions/admissions.
     *
     * Suspension preserves policy evidence and does not interrupt active
     * monotonic stop/isolation or pending-result tracking.
     *
     * @param enabled  New admission-enable flag.
     */
    void setAutomaticAdmissionEnabled(bool enabled) { automatic_admission_enabled_ = enabled; }
    /**
     * @brief True when automatic admission is enabled.
     * @return Automatic admission flag.
     */
    bool automaticAdmissionEnabled() const { return automatic_admission_enabled_; }

private:
    friend class CcuRuntime;
    bool recoverPolicy(irr_time_us now_us);
    bool configuration_managed_ = false;
    bool configuration_authority_ready_ = false;
    /* Identity-keyed line authorization for every physical request. It is not
     * an entry lookup: unmanaged admission must consult it too. */
    bool (*line_enabled_)(void *, uint32_t pc_serial, uint8_t line) = nullptr;
    void *line_enabled_ctx_ = nullptr;
    bool policy_ready_ = true;
    irr_time_us policy_recovery_now_ = 0;
    /**
     * @brief Per-entry runtime state paired with a WateringEntry.
     */
    struct EntryState {
        irr_scheduler_t scheduler{}; /**< recurrence scheduler state */
        irr_moisture_t moisture{};   /**< moisture policy state */
        irr_operation_id_t moisture_pending = IRR_OPERATION_ID_NONE; /**< admitted moisture operation */
        bool moisture_terminal_observed = false; /**< terminal Done seen for pending work */
        bool evaluated = false; /**< structural edits must not reset policy history */
    };
    bool persistPolicy(size_t index, const EntryState &state);
    static bool restorePolicy(const WateringEntry &entry, const uint8_t *bytes,
                              irr_time_us now_us, EntryState &state);
    static bool validatePolicy(void *ctx, const uint8_t *bytes, uint8_t len, bool apply);
    static bool admissionPolicy(void *ctx, const DeliveryRequest &request,
                               irr_time_us now_us, uint64_t &reserved_ul);

    /**
     * @brief Build a delivery request for an entry and enqueue it.
     * @param e                    Plan entry.
     * @param volume_ul            Volume for this delivery.
     * @param trigger              Operation trigger.
     * @param now_us               Current monotonic instant.
     * @param admitted_id          Receives the admitted operation id, or NULL.
     * @param window_close_us      Watering-window close instant.
     * @param civil_open_epoch_s   Civil window open epoch seconds.
     * @param civil_close_epoch_s  Civil window close epoch seconds.
     * @return                     true when the delivery was admitted.
     */
    bool enqueueEntry(const WateringEntry &e, uint64_t volume_ul,
                      irr_operation_trigger_t trigger, irr_time_us now_us,
                      irr_operation_id_t *admitted_id = nullptr,
                      irr_time_us window_close_us = IRR_TIME_NEVER,
                      int64_t civil_open_epoch_s = 0, int64_t civil_close_epoch_s = 0);

    CommissioningCoordinator &cc_; /**< commissioning inventory */
    DeviceSupervisor &sup_;        /**< device supervisor */
    WateringCoordinator &wc_;      /**< delivery sequencer */
    WateringEntry entries_[kMaxEntries]; /**< plan entries */
    EntryState states_[kMaxEntries]; /**< per-entry runtime state */
    size_t count_ = 0;             /**< number of plan entries */
    uint32_t schedules_claimed_ = 0; /**< schedule occurrences claimed */
    uint32_t doses_released_ = 0;  /**< moisture doses released */
    bool automatic_admission_enabled_ = true; /**< automatic admission gate */
    bool clean_frozen_ = false;
    uint8_t retained_policy_[kMaxEntries][kPolicyV4Bytes]{};
    /* Transient civil context for the synchronous admission barrier. */
    int64_t admission_civil_epoch_s_ = kCivilEpochUnavailable;
    bool admission_civil_valid_ = false;
    irr_time_us last_policy_step_us_ = -1;
    bool scheduled_admission_pending_ = false;
    ScheduledOccurrenceIdentity scheduled_admission_{};
    int64_t scheduled_admission_epoch_s_ = -1;
    irr_time_us scheduled_admission_now_us_ = -1;
    WateringEntry prepared_entry_{};
    EntryState prepared_state_{};
    size_t prepared_index_ = 0;
    bool prepared_ = false;
    bool prepared_delete_ = false;
};

} // namespace wc
} // namespace irr

#endif /* IRR_CONTROLLERS_WC_CCU_WATERING_LOOP_H */
