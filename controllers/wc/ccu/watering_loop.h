#ifndef IRR_CONTROLLERS_WC_CCU_WATERING_LOOP_H
#define IRR_CONTROLLERS_WC_CCU_WATERING_LOOP_H

/*
 * End-to-end watering loop (S13 integration), C++17 WC class.
 *
 * Ties the decision primitives (recurrence scheduler, moisture campaign) and
 * the manual one-shot request path to the WateringCoordinator delivery
 * sequencer. Each plan entry is OFF, schedule-driven or moisture-driven. A
 * recurrence in moisture mode gates eligibility only, never a second dose.
 * The loop evaluates due occurrences or dry-soil doses on every step,
 * claims/records them only once the corresponding delivery has actually been
 * enqueued, and then advances the coordinator so the real PC/VC cores execute
 * the ordered dose.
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
typedef void (*MoistureSampleFn)(void *ctx, uint32_t sensor_serial,
                                 irr_time_us now_us, irr_telemetry_t *out);

struct WateringEntry {
    int destination = -1;
    uint32_t vc_serial = 0;
    uint32_t pc_serial = 0;
    uint8_t valve_index = 0;      /* PC outlet (0..3) for this entry's line */
    uint64_t volume_ul = 0;      /* schedule dose (and manual dose) */
    irr_time_us deadline_us = 0; /* per-delivery absolute deadline (delta) */
    irr_time_us permit_us = 0;   /* PC permit (delta) */

    irr_recurrence_t schedule{};
    bool schedule_enabled = false; /* moisture mode: eligibility gate only */

    irr_moisture_config_t moisture{};
    bool moisture_enabled = false; /* selects moisture instead of schedule */
    uint32_t moisture_sensor_serial = 0; /* explicit soil source; 0 = unbound */
};

class WateringLoop {
public:
    /* One plan entry per irrigation destination: up to 32 VCs plus 4 VC-less
     * lines (D9/D10). Bounded static arrays only. */
    static constexpr size_t kMaxEntries = 36;

    WateringLoop(CommissioningCoordinator &cc, DeviceSupervisor &sup,
                 WateringCoordinator &wc);

    /* Add a plan entry. Returns false when full or the destination collides
     * with an existing entry, or a selected recurrence/moisture config is invalid. */
    bool addEntry(const WateringEntry &e);

    /* Maintain admitted moisture work independently of calendar eligibility.
     * Call before advancing the coordinator on paths that bypass policy step.
     * Only the admitted operation's Done can release pending, at a valid time. */
    void trackPending(irr_time_us now_us);

    /* Advance one step: evaluate due schedule occurrences and dry-soil doses,
     * enqueue their deliveries, then step the coordinator and return the
     * command to apply to the actuator cores. `moisture_fn` may be null when
     * no entry is moisture-driven. */
    WcCommand step(irr_time_us now_us, int64_t epoch_s,
                   const WateringCoordinator::Feedback &fb,
                    MoistureSampleFn moisture_fn, void *moisture_ctx);

    /* Manual one-shot delivery (bypasses schedule/moisture). */
    bool manualDeliver(int destination, uint32_t vc_serial, uint32_t pc_serial,
                       uint8_t valve_index, uint64_t volume_ul,
                       irr_time_us deadline_us, irr_time_us permit_us,
                       irr_time_us now_us);

    size_t entryCount() const { return count_; }
    const WateringEntry &entry(size_t i) const { return entries_[i]; }
    bool busy() const { return wc_.active(); }
    uint64_t accounted(int destination) const
    {
        return wc_.volumeAccounted(destination);
    }
    uint32_t schedulesClaimed() const { return schedules_claimed_; }
    uint32_t dosesReleased() const { return doses_released_; }
    /* Read-only, claim/watermark-aware recurrence preview for schedule policy.
     * No delivery/arming/budget permission is implied. Moisture gates are not
     * scheduled doses and return false, as do invalid indices/pending scans. */
    bool nextScheduledOccurrence(size_t index, int64_t from_epoch,
                                   int64_t *occurrence_epoch, int64_t *window_close) const;

    /* Owner-thread bounded policy ports, not a durable config transaction.
     * Only moisture parameters can change here; bindings/policy/recurrence are
     * not rebuilt. Admitted work blocks edits/rearm; restrictions survive saves. */
    bool reconfigureMoisture(size_t index, const irr_moisture_config_t &cfg,
                              irr_time_us now_us);
    bool rearmMoisture(size_t index, irr_time_us now_us);
    bool moistureState(size_t index, irr_moisture_t &out) const;
    /* Suspend suggestions/admissions without discarding policy evidence or
     * interrupting active monotonic stop/isolation and pending-result tracking. */
    void setAutomaticAdmissionEnabled(bool enabled) { automatic_admission_enabled_ = enabled; }
    bool automaticAdmissionEnabled() const { return automatic_admission_enabled_; }

private:
    struct EntryState {
        irr_scheduler_t scheduler;
        irr_moisture_t moisture;
        irr_operation_id_t moisture_pending = IRR_OPERATION_ID_NONE;
        bool moisture_terminal_observed = false;
    };

    bool enqueueEntry(const WateringEntry &e, uint64_t volume_ul,
                      irr_operation_trigger_t trigger, irr_time_us now_us,
                      irr_operation_id_t *admitted_id = nullptr,
                      irr_time_us window_close_us = IRR_TIME_NEVER,
                      int64_t civil_open_epoch_s = 0, int64_t civil_close_epoch_s = 0);

    CommissioningCoordinator &cc_;
    DeviceSupervisor &sup_;
    WateringCoordinator &wc_;
    WateringEntry entries_[kMaxEntries];
    EntryState states_[kMaxEntries];
    size_t count_ = 0;
    uint32_t schedules_claimed_ = 0;
    uint32_t doses_released_ = 0;
    bool automatic_admission_enabled_ = true;
};

} // namespace wc
} // namespace irr

#endif /* IRR_CONTROLLERS_WC_CCU_WATERING_LOOP_H */
