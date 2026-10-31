#include "controllers/wc/ccu/watering_loop.h"

namespace irr {
namespace wc {

namespace {

/* True when `now_epoch` falls inside a recurrence's watering window (a night
 * window may cross midnight, so both today's and yesterday's occurrence are
 * considered). Independent of whether the occurrence was already claimed, so
 * it can gate the moisture campaign throughout the window. */
bool window_open_for(const irr_recurrence_t *r, int64_t now_epoch)
{
    for (int i = 0; i < 2; i++) {
        int64_t occ = irr_recur_occurrence_epoch(r, now_epoch - (int64_t)i * 86400);
        if (occ < 0) {
            continue;
        }
        int64_t close = occ + (int64_t)r->window_minutes * 60;
        if (now_epoch >= occ && now_epoch < close) {
            return true;
        }
    }
    return false;
}

} // namespace

WateringLoop::WateringLoop(CommissioningCoordinator &cc, DeviceSupervisor &sup,
                           WateringCoordinator &wc)
    : cc_(cc), sup_(sup), wc_(wc)
{
}

bool WateringLoop::addEntry(const WateringEntry &e)
{
    if (count_ >= kMaxEntries) {
        return false;
    }
    for (size_t i = 0; i < count_; i++) {
        if (entries_[i].destination == e.destination) {
            return false; /* one plan per destination */
        }
    }
    entries_[count_] = e;
    if (e.schedule_enabled) {
        irr_scheduler_init(&states_[count_].scheduler, &entries_[count_].schedule);
        states_[count_].scheduler_initialized = true;
    }
    if (e.moisture_enabled) {
        irr_moisture_init(&states_[count_].moisture, &entries_[count_].moisture);
        states_[count_].moisture_initialized = true;
    }
    count_++;
    return true;
}

bool WateringLoop::manualDeliver(int destination, uint32_t vc_serial,
                                 uint32_t pc_serial, uint8_t valve_index,
                                 uint64_t volume_ul, irr_time_us deadline_us,
                                 irr_time_us permit_us)
{
    DeliveryRequest r;
    r.destination = destination;
    r.vc_serial = vc_serial;
    r.pc_serial = pc_serial;
    r.valve_index = valve_index;
    r.volume_ul = volume_ul;
    r.deadline = deadline_us;
    r.pc_permit_us = permit_us;
    return wc_.enqueue(r);
}

bool WateringLoop::enqueueEntry(const WateringEntry &e, uint64_t volume_ul,
                                irr_time_us now_us)
{
    DeliveryRequest r;
    r.destination = e.destination;
    r.vc_serial = e.vc_serial;
    r.pc_serial = e.pc_serial;
    r.valve_index = e.valve_index;
    r.volume_ul = volume_ul;
    r.deadline = now_us + e.deadline_us;
    r.pc_permit_us = e.permit_us;
    return wc_.enqueue(r);
}

WcCommand WateringLoop::step(irr_time_us now_us, int64_t epoch_s,
                             const WateringCoordinator::Feedback &fb,
                             const irr_telemetry_t *moisture, int32_t day_index)
{
    for (size_t i = 0; i < count_; i++) {
        WateringEntry &e = entries_[i];
        EntryState &st = states_[i];

        /* Schedule-driven: claim only once the delivery is actually enqueued,
         * so a full queue never loses an occurrence. */
        if (e.schedule_enabled) {
            irr_scheduler_advance(&st.scheduler, epoch_s);
            int64_t occ = 0;
            int64_t close = 0;
            if (irr_scheduler_due(&st.scheduler, epoch_s, &occ, &close) &&
                enqueueEntry(e, e.volume_ul, now_us)) {
                irr_scheduler_claim(&st.scheduler, occ);
                schedules_claimed_++;
            }
        }

        /* Moisture-driven: the watering window is derived from the entry's own
         * schedule (or always open for a moisture-only entry). */
        if (e.moisture_enabled && moisture != nullptr) {
            irr_moisture_inputs_t in;
            in.moisture = *moisture;
            in.now_epoch = epoch_s;
            in.day_index = day_index;
            in.window_open = e.schedule_enabled
                                 ? window_open_for(&e.schedule, epoch_s)
                                 : true;
            irr_moisture_outputs_t out;
            irr_moisture_update(&st.moisture, &in, &out);
            if (out.dose_now && enqueueEntry(e, out.dose_ul, now_us)) {
                irr_moisture_record_dose(&st.moisture, out.dose_ul, epoch_s);
                doses_released_++;
            }
        }
    }

    return wc_.step(now_us, fb);
}

} // namespace wc
} // namespace irr
