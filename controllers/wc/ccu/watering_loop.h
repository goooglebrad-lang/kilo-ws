#ifndef IRR_CONTROLLERS_WC_CCU_WATERING_LOOP_H
#define IRR_CONTROLLERS_WC_CCU_WATERING_LOOP_H

/*
 * End-to-end watering loop (S13 integration), C++17 WC class.
 *
 * Ties the decision primitives (recurrence scheduler, moisture campaign) and
 * the manual one-shot request path to the WateringCoordinator delivery
 * sequencer. Each plan entry is either schedule-driven, moisture-driven or
 * both: the loop evaluates due occurrences and dry-soil doses on every step,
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

struct WateringEntry {
    int destination = -1;
    uint32_t vc_serial = 0;
    uint32_t pc_serial = 0;
    uint8_t valve_index = 0;      /* PC outlet (0..3) for this entry's line */
    uint64_t volume_ul = 0;      /* schedule dose (and manual dose) */
    irr_time_us deadline_us = 0; /* per-delivery absolute deadline (delta) */
    irr_time_us permit_us = 0;   /* PC permit (delta) */

    irr_recurrence_t schedule;
    bool schedule_enabled = false;

    irr_moisture_config_t moisture;
    bool moisture_enabled = false;
};

class WateringLoop {
public:
    /* One plan entry per irrigation destination: up to 32 VCs plus 4 VC-less
     * lines (D9/D10). Bounded static arrays only. */
    static constexpr size_t kMaxEntries = 36;

    WateringLoop(CommissioningCoordinator &cc, DeviceSupervisor &sup,
                 WateringCoordinator &wc);

    /* Add a plan entry. Returns false when full or the destination collides
     * with an existing entry. */
    bool addEntry(const WateringEntry &e);

    /* Advance one step: evaluate due schedule occurrences and dry-soil doses,
     * enqueue their deliveries, then step the coordinator and return the
     * command to apply to the actuator cores. `moisture` may be null when no
     * entry is moisture-driven. */
    WcCommand step(irr_time_us now_us, int64_t epoch_s,
                   const WateringCoordinator::Feedback &fb,
                   const irr_telemetry_t *moisture, int32_t day_index);

    /* Manual one-shot delivery (bypasses schedule/moisture). */
    bool manualDeliver(int destination, uint32_t vc_serial, uint32_t pc_serial,
                       uint8_t valve_index, uint64_t volume_ul,
                       irr_time_us deadline_us, irr_time_us permit_us);

    size_t entryCount() const { return count_; }
    const WateringEntry &entry(size_t i) const { return entries_[i]; }
    bool busy() const { return wc_.active(); }
    uint64_t accounted(int destination) const
    {
        return wc_.volumeAccounted(destination);
    }
    uint32_t schedulesClaimed() const { return schedules_claimed_; }
    uint32_t dosesReleased() const { return doses_released_; }

private:
    struct EntryState {
        irr_scheduler_t scheduler;
        irr_moisture_t moisture;
        bool scheduler_initialized = false;
        bool moisture_initialized = false;
    };

    bool enqueueEntry(const WateringEntry &e, uint64_t volume_ul,
                      irr_time_us now_us);

    CommissioningCoordinator &cc_;
    DeviceSupervisor &sup_;
    WateringCoordinator &wc_;
    WateringEntry entries_[kMaxEntries];
    EntryState states_[kMaxEntries];
    size_t count_ = 0;
    uint32_t schedules_claimed_ = 0;
    uint32_t doses_released_ = 0;
};

} // namespace wc
} // namespace irr

#endif /* IRR_CONTROLLERS_WC_CCU_WATERING_LOOP_H */
