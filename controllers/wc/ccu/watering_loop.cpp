/**
 * @file watering_loop.cpp
 * @brief Implementation of the end-to-end watering loop.
 * @req WC-T-008
 */

#include "controllers/wc/ccu/watering_loop.h"

namespace irr {
namespace wc {

namespace {

/* A fresh claim-free scheduler shares the full bounded window-span predicate,
 * independent of occurrence claims. Even multi-day windows remain eligible. */
/**
 * @brief Test whether a recurrence window is open at @p now_epoch.
 */
bool window_open_for(const irr_recurrence_t *r, int64_t now_epoch,
                      int64_t *open_epoch, int64_t *close_epoch)
{
    irr_scheduler_t gate;
    irr_scheduler_init(&gate, r);
    return irr_scheduler_due(&gate, now_epoch, open_epoch, close_epoch);
}

/**
 * @brief Convert a civil window-close epoch into a monotonic close instant.
 *
 * Trims one whole second to avoid inventing a subsecond clock phase; returns
 * @p now_us when the window is not in the future.
 *
 */
irr_time_us window_close_at(int64_t close_epoch, int64_t epoch_s, irr_time_us now_us)
{
    if (epoch_s < 0 || close_epoch <= epoch_s) return now_us;
    /* epoch_s is whole seconds: trim one second rather than inventing a
     * subsecond clock phase and granting permission past the civil close. */
    int64_t remaining = close_epoch - epoch_s - 1;
    if (remaining <= 0 || remaining > INT64_MAX / INT64_C(1000000)) return now_us;
    irr_time_us close = irr_time_add_us(now_us, remaining * INT64_C(1000000));
    return close == IRR_TIME_NEVER ? now_us : close;
}

} // namespace

/**
 * @brief Construct a loop over the given coordinators.
 */
WateringLoop::WateringLoop(CommissioningCoordinator &cc, DeviceSupervisor &sup,
                           WateringCoordinator &wc)
    : cc_(cc), sup_(sup), wc_(wc)
{
}

/**
 * @brief Add a plan entry.
 *           selected recurrence/moisture config is invalid.
 */
bool WateringLoop::addEntry(const WateringEntry &e)
{
    if (count_ >= kMaxEntries ||
        (e.schedule_enabled && !irr_recurrence_valid(&e.schedule)) ||
        (e.moisture_enabled && (e.moisture_sensor_serial == 0u ||
                              !irr_moisture_config_valid(&e.moisture)))) {
        return false;
    }
    for (size_t i = 0; i < count_; i++) {
        if (entries_[i].destination == e.destination) {
            return false; /* one plan per destination */
        }
    }
    entries_[count_] = e;
    if (e.schedule_enabled && !e.moisture_enabled) {
        irr_scheduler_init(&states_[count_].scheduler, &entries_[count_].schedule);
    }
    if (e.moisture_enabled) {
        irr_moisture_init(&states_[count_].moisture, &entries_[count_].moisture);
    }
    count_++;
    return true;
}

/**
 * @brief Read-only recurrence preview for one plan entry.
 */
bool WateringLoop::nextScheduledOccurrence(size_t index, int64_t from_epoch,
                                            int64_t *occurrence_epoch,
                                            int64_t *window_close) const
{
    return index < count_ && entries_[index].schedule_enabled &&
        !entries_[index].moisture_enabled &&
        irr_scheduler_next(&states_[index].scheduler, from_epoch,
                             occurrence_epoch, window_close);
}

/**
 * @brief Change an entry's moisture parameters.
 */
bool WateringLoop::reconfigureMoisture(size_t index, const irr_moisture_config_t &cfg,
                                       irr_time_us now_us)
{
    if (index >= count_ || !entries_[index].moisture_enabled ||
        states_[index].moisture_pending != IRR_OPERATION_ID_NONE) return false;
    irr_moisture_t candidate = states_[index].moisture;
    if (!irr_moisture_reconfigure(&candidate, &cfg, now_us)) return false;
    states_[index].moisture = candidate;
    entries_[index].moisture = cfg;
    return true;
}

/**
 * @brief Re-arm moisture policy for an entry.
 */
bool WateringLoop::rearmMoisture(size_t index, irr_time_us now_us)
{
    return index < count_ && entries_[index].moisture_enabled &&
        states_[index].moisture_pending == IRR_OPERATION_ID_NONE &&
        !wc_.active() && !wc_.hasQueuedWork() &&
        irr_moisture_rearm(&states_[index].moisture, now_us);
}

/**
 * @brief Read an entry's moisture state.
 */
bool WateringLoop::moistureState(size_t index, irr_moisture_t &out) const
{
    if (index >= count_ || !entries_[index].moisture_enabled) return false;
    out = states_[index].moisture;
    return true;
}

/**
 * @brief Queue a manual one-shot delivery.
 */
bool WateringLoop::manualDeliver(int destination, uint32_t vc_serial,
                                 uint32_t pc_serial, uint8_t valve_index,
                                 uint64_t volume_ul, irr_time_us deadline_us,
                                 irr_time_us permit_us, irr_time_us now_us)
{
    DeliveryRequest r;
    r.destination = destination;
    r.vc_serial = vc_serial;
    r.pc_serial = pc_serial;
    r.valve_index = valve_index;
    r.volume_ul = volume_ul;
    r.deadline = deadline_us;
    r.pc_permit_us = permit_us;
    r.trigger = IRR_OP_TRIGGER_MANUAL;
    return wc_.enqueue(r, now_us);
}

/**
 * @brief Build a delivery request for an entry and enqueue it.
 */
bool WateringLoop::enqueueEntry(const WateringEntry &e, uint64_t volume_ul,
                                irr_operation_trigger_t trigger,
                                irr_time_us now_us, irr_operation_id_t *admitted_id,
                                irr_time_us window_close_us, int64_t civil_open_epoch_s,
                                int64_t civil_close_epoch_s)
{
    DeliveryRequest r;
    r.destination = e.destination;
    r.vc_serial = e.vc_serial;
    r.pc_serial = e.pc_serial;
    r.valve_index = e.valve_index;
    r.volume_ul = volume_ul;
    r.deadline = irr_time_add_us(now_us, e.deadline_us);
    r.pc_permit_us = e.permit_us;
    r.trigger = trigger;
    r.window_start_us = window_close_us == IRR_TIME_NEVER ? IRR_TIME_NEVER : now_us;
    r.window_close_us = window_close_us;
    r.civil_open_epoch_s = civil_open_epoch_s;
    r.civil_close_epoch_s = civil_close_epoch_s;
    return wc_.enqueue(r, now_us, admitted_id);
}

/**
 * @brief Maintain admitted moisture work independently of calendar eligibility.
 */
void WateringLoop::trackPending(irr_time_us now_us)
{
    for (size_t i = 0; i < count_; ++i) {
        EntryState &st = states_[i];
        if (st.moisture_pending == IRR_OPERATION_ID_NONE) continue;
        if (wc_.phase() == DeliveryPhase::Done &&
            wc_.current().operation_id == st.moisture_pending)
            st.moisture_terminal_observed = true;
        if (!irr_moisture_hold(&st.moisture, now_us)) continue;
        if (st.moisture_terminal_observed) {
            st.moisture_pending = IRR_OPERATION_ID_NONE;
            st.moisture_terminal_observed = false;
        }
    }
}

/**
 * @brief Advance one step: evaluate, enqueue, then step the coordinator.
 */
WcCommand WateringLoop::step(irr_time_us now_us, int64_t epoch_s,
                             const WateringCoordinator::Feedback &fb,
                             MoistureSampleFn moisture_fn, void *moisture_ctx)
{
    trackPending(now_us);
    if (!automatic_admission_enabled_) return wc_.step(now_us, fb, epoch_s);
    for (size_t i = 0; i < count_; i++) {
        WateringEntry &e = entries_[i];
        EntryState &st = states_[i];

        /* Schedule-driven: claim only once the delivery is actually enqueued,
         * so a full queue never loses an occurrence. */
        if (e.schedule_enabled && !e.moisture_enabled) {
            irr_scheduler_advance(&st.scheduler, epoch_s);
            int64_t occ = 0;
            int64_t close = 0;
            if (irr_scheduler_due(&st.scheduler, epoch_s, &occ, &close) &&
                 enqueueEntry(e, e.volume_ul, IRR_OP_TRIGGER_SCHEDULED,
                              now_us, nullptr, window_close_at(close, epoch_s, now_us),
                              occ, close)) {
                irr_scheduler_claim(&st.scheduler, occ);
                schedules_claimed_++;
            }
        }

        /* Moisture-driven: each entry evaluates its own zone's sample via the
         * per-VC source; the watering window is derived from the entry's own
         * schedule (or always open for a moisture-only entry). */
        if (e.moisture_enabled && st.moisture_pending == IRR_OPERATION_ID_NONE &&
            moisture_fn != nullptr) {
            irr_telemetry_t m{};
            m.quality = IRR_QUALITY_UNSUPPORTED;
            moisture_fn(moisture_ctx, e.moisture_sensor_serial, now_us, &m);
            irr_moisture_inputs_t in;
            in.moisture = m;
            in.now_us = now_us;
            int64_t open_epoch = 0, close_epoch = 0;
            in.window_open = !e.schedule_enabled ||
                window_open_for(&e.schedule, epoch_s, &open_epoch, &close_epoch);
            irr_time_us close_us = IRR_TIME_NEVER;
            if (in.window_open && e.schedule_enabled) {
                close_us = window_close_at(close_epoch, epoch_s, now_us);
                in.window_open = close_us > now_us;
            }
            irr_moisture_outputs_t out;
            irr_moisture_update(&st.moisture, &in, &out);
            irr_operation_id_t id = IRR_OPERATION_ID_NONE;
            if (out.dose_now &&
                enqueueEntry(e, out.dose_ul, IRR_OP_TRIGGER_MOISTURE,
                              now_us, &id, close_us, open_epoch, close_epoch)) {
                (void)irr_moisture_record_dose(&st.moisture, out.dose_ul, now_us);
                st.moisture_pending = id;
                doses_released_++;
            }
        }
    }

    return wc_.step(now_us, fb, epoch_s);
}

} // namespace wc
} // namespace irr
