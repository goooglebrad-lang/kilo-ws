/**
 * @file wc_coordinator.cpp
 * @brief Implementation of the WC commissioning, supervision and delivery
 *        sequencing classes.
 * @req WC-T-007
 * @req WC-T-008
 */

#include "controllers/wc/ccu/wc_coordinator.h"

namespace irr {
namespace wc {

namespace {

/* Every ordinary PC stop is bound to the operation it terminates so a stale
 * frame cannot stop a newer delivery on the same outlet. */
/**
 * @brief Build an operation-bound PC-stop command.
 */
WcCommand stopPc(const DeliveryRequest &r)
{
    WcCommand cmd{WcCmdKind::PcStop, r.pc_serial, 0};
    cmd.operation_id = r.operation_id;
    return cmd;
}

/**
 * @brief True when @p now lies within the request's monotonic window.
 */
bool withinWindow(const DeliveryRequest &r, irr_time_us now)
{
    return now >= 0 && now != IRR_TIME_NEVER &&
        (r.window_start_us == IRR_TIME_NEVER || now >= r.window_start_us) &&
        (r.window_close_us == IRR_TIME_NEVER || now < r.window_close_us);
}

/**
 * @brief Latest instant a delivery can finish, including stop/isolation.
 */
irr_time_us completionBound(const DeliveryRequest &r, irr_time_us now)
{
    irr_time_us end = r.deadline > now ? r.deadline : now;
    return irr_time_add_us(end, WateringCoordinator::kPcTerminalTimeoutUs +
        (r.vc_serial == 0 ? 0 : WateringCoordinator::kVcCloseTimeoutUs));
}

/**
 * @brief True when a request fits the remaining civil window.
 */
bool withinCivilWindow(const DeliveryRequest &r, int64_t epoch_s, irr_time_us now)
{
    if (r.civil_close_epoch_s == 0) return true;
    if (epoch_s < r.civil_open_epoch_s || epoch_s >= r.civil_close_epoch_s)
        return false;
    irr_time_us end = completionBound(r, now);
    if (end == IRR_TIME_NEVER || end <= now) return false;
    /* The calendar sample is whole seconds, so reserve the unknown phase rather
     * than granting another fractional second at the civil close. */
    int64_t remaining_s = r.civil_close_epoch_s - epoch_s - 1;
    irr_time_us budget = end - now;
    int64_t required_s = budget / 1000000 + (budget % 1000000 != 0);
    return remaining_s >= required_s;
}

} // namespace

/* ------------------------------------------------------------------------- */
/* CommissioningCoordinator                                                    */
/* ------------------------------------------------------------------------- */

/**
 * @brief Add a device to the inventory.
 */
bool CommissioningCoordinator::addDevice(uint32_t serial, DeviceRole role,
                                         uint32_t address)
{
    if (serial == 0u || address == 0u || address > 254u ||
        (unsigned)role > (unsigned)DeviceRole::Ccu || count_ >= kMaxDevices) {
        return false;
    }
    if (find(serial) != nullptr) {
        return false;
    }
    DeviceRecord &d = devices_[count_++];
    d = DeviceRecord{};
    d.serial = serial;
    d.role = role;
    d.address = address;
    return true;
}

/**
 * @brief Bind a device serial to a destination.
 */
bool CommissioningCoordinator::bindDestination(uint32_t serial, int destination)
{
    DeviceRecord *d = find(serial);
    if (d == nullptr || d->retired || destination < 0 || destination >= kMaxDestinations) {
        return false;
    }
    /* A destination is owned by exactly one device. */
    DeviceRecord *existing = findByDestination(destination);
    if (existing != nullptr && existing->serial != serial) {
        return false;
    }
    d->destination = destination;
    return true;
}

/**
 * @brief Publish an explicit commissioned zone identity.
 */
bool CommissioningCoordinator::bindZone(irr_zone_id_t zone_id, int destination,
                                         uint32_t pc_serial, uint32_t vc_serial,
                                         uint8_t physical_outlet)
{
    const DeviceRecord *pc = find(pc_serial);
    const DeviceRecord *vc = vc_serial == 0u ? nullptr : find(vc_serial);
    if (!irr_zone_id_valid(zone_id) || pc_serial == 0u ||
        destination < 0 || destination >= kMaxDestinations ||
        physical_outlet > IRR_ZONE_PHYSICAL_OUTLET_MAX || pc == nullptr || pc->retired ||
        pc->role != DeviceRole::Pc || (vc_serial != 0u &&
        (vc == nullptr || vc->retired || vc->role != DeviceRole::Vc || vc->destination != destination)))
        return false;
    for (size_t i = 0; i < zone_count_; ++i) {
        const ZoneBinding &z = zones_[i];
        if (z.zone_id == zone_id || z.destination == destination)
            return z.zone_id == zone_id && z.destination == destination &&
                z.target.pc_serial == pc_serial && z.target.vc_serial == vc_serial &&
                z.target.physical_outlet == physical_outlet;
        if (vc_serial == 0u && z.target.vc_serial == 0u &&
            z.target.pc_serial == pc_serial && z.target.physical_outlet == physical_outlet)
            return false;
    }
    if (zone_count_ >= (size_t)kMaxDestinations) return false;
    zones_[zone_count_++] = ZoneBinding{zone_id, destination,
                                       {pc_serial, vc_serial, physical_outlet}};
    return true;
}

/**
 * @brief Find the zone binding for a destination.
 */
const ZoneBinding *CommissioningCoordinator::zoneForDestination(int destination) const
{
    for (size_t i = 0; i < zone_count_; ++i)
        if (zones_[i].destination == destination) return &zones_[i];
    return nullptr;
}

/**
 * @brief Replace a device serial, preserving historical identity.
 */
bool CommissioningCoordinator::replaceDevice(uint32_t old_serial,
                                             uint32_t new_serial,
                                             uint32_t new_address)
{
    DeviceRecord *old = find(old_serial);
    if (old == nullptr || old->retired || new_serial == 0u || new_address == 0u ||
        new_address > 254u || find(new_serial) != nullptr) {
        return false;
    }
    if (count_ >= kMaxDevices) {
        return false;
    }

    DeviceRecord &d = devices_[count_++];
    d = DeviceRecord{};
    d.serial = new_serial;
    d.role = old->role;
    d.address = new_address;
    d.destination = old->destination;      /* same physical position */
    d.lifetime_volume_ul = old->lifetime_volume_ul; /* preserved history */
    d.lifetime_cycles = old->lifetime_cycles;
    /* Calibration and arming are separated: revision resets and the new serial
     * must be explicitly re-armed (SC86). */
    d.revision = 0;
    d.armed = false;

    for (size_t i = 0; i < zone_count_; ++i) {
        irr_operation_binding_t &target = zones_[i].target;
        if (target.pc_serial == old_serial) target.pc_serial = new_serial;
        if (target.vc_serial == old_serial) target.vc_serial = new_serial;
    }

    /* Retire the old identity so it no longer owns the destination and cannot
     * be reached or armed; otherwise validateTopology() rejects the shared
     * destination (F34). */
    old->destination = kNoDestination;
    old->armed = false;
    old->link_up = false;
    old->awaiting_ack = false;
    old->lease_expiry_us = 0;
    old->retired = true;
    return true;
}

/**
 * @brief Set a device's configuration revision.
 */
bool CommissioningCoordinator::setRevision(uint32_t serial, uint32_t revision)
{
    DeviceRecord *d = find(serial);
    if (d == nullptr || d->retired) {
        return false;
    }
    d->revision = revision;
    return true;
}

/**
 * @brief Arm a device for actuation.
 */
bool CommissioningCoordinator::arm(uint32_t serial)
{
    DeviceRecord *d = find(serial);
    if (d == nullptr || d->retired) {
        return false;
    }
    d->armed = true;
    return true;
}

/**
 * @brief Disarm a device.
 */
bool CommissioningCoordinator::disarm(uint32_t serial)
{
    DeviceRecord *d = find(serial);
    if (d == nullptr || d->retired) {
        return false;
    }
    d->armed = false;
    return true;
}

/**
 * @brief Validate the inventory topology.
 */
bool CommissioningCoordinator::validateTopology() const
{
    for (size_t i = 0; i < count_; i++) {
        const DeviceRecord &a = devices_[i];
        if (a.destination == kNoDestination) {
            continue;
        }
        for (size_t j = i + 1; j < count_; j++) {
            const DeviceRecord &b = devices_[j];
            if (b.destination != kNoDestination &&
                a.destination == b.destination) {
                return false; /* duplicate destination */
            }
        }
    }
    return true;
}

/**
 * @brief Find a device by serial.
 */
DeviceRecord *CommissioningCoordinator::find(uint32_t serial)
{
    for (size_t i = 0; i < count_; i++) {
        if (devices_[i].serial == serial) {
            return &devices_[i];
        }
    }
    return nullptr;
}

/**
 * @brief Find a device by serial (const).
 */
const DeviceRecord *CommissioningCoordinator::find(uint32_t serial) const
{
    for (size_t i = 0; i < count_; i++) {
        if (devices_[i].serial == serial) {
            return &devices_[i];
        }
    }
    return nullptr;
}

/**
 * @brief Find a device by destination.
 */
DeviceRecord *CommissioningCoordinator::findByDestination(int destination)
{
    for (size_t i = 0; i < count_; i++) {
        if (devices_[i].destination == destination) {
            return &devices_[i];
        }
    }
    return nullptr;
}

/**
 * @brief Find a device by destination (const).
 */
const DeviceRecord *CommissioningCoordinator::findByDestination(int destination) const
{
    for (size_t i = 0; i < count_; i++) {
        if (devices_[i].destination == destination) {
            return &devices_[i];
        }
    }
    return nullptr;
}

/**
 * @brief Access a device by index.
 */
DeviceRecord *CommissioningCoordinator::at(size_t i)
{
    return (i < count_) ? &devices_[i] : nullptr;
}

/**
 * @brief Access a device by index (const).
 */
const DeviceRecord *CommissioningCoordinator::at(size_t i) const
{
    return (i < count_) ? &devices_[i] : nullptr;
}

/* ------------------------------------------------------------------------- */
/* DeviceSupervisor                                                           */
/* ------------------------------------------------------------------------- */

/**
 * @brief Record link state for a device.
 */
void DeviceSupervisor::noteLink(uint32_t serial, bool up, irr_time_us now)
{
    DeviceRecord *d = commissioning_.find(serial);
    if (d == nullptr || d->retired) {
        return;
    }
    d->link_up = up;
    d->last_heard_us = now;
    if (!up) {
        d->awaiting_ack = false;
    }
}

/**
 * @brief Record pending-ACK state for a device.
 */
void DeviceSupervisor::markAckPending(uint32_t serial, bool pending, irr_time_us now)
{
    DeviceRecord *d = commissioning_.find(serial);
    if (d == nullptr || d->retired) {
        return;
    }
    d->awaiting_ack = pending;
    if (pending) {
        d->last_heard_us = now;
    }
}

/**
 * @brief Record a confirmed lease expiry.
 */
void DeviceSupervisor::setLease(uint32_t serial, irr_time_us expiry_us)
{
    DeviceRecord *d = commissioning_.find(serial);
    if (d == nullptr || d->retired || expiry_us < 0 || expiry_us == IRR_TIME_NEVER) {
        return;
    }
    d->lease_expiry_us = expiry_us;
}

/**
 * @brief True when the device link is up.
 */
bool DeviceSupervisor::reachable(uint32_t serial) const
{
    const DeviceRecord *d = commissioning_.find(serial);
    return d != nullptr && !d->retired && d->link_up;
}

/**
 * @brief True when the confirmed lease still holds.
 */
bool DeviceSupervisor::leaseHolds(uint32_t serial, irr_time_us now) const
{
    const DeviceRecord *d = commissioning_.find(serial);
    return d != nullptr && !d->retired && now >= 0 && now != IRR_TIME_NEVER &&
        d->lease_expiry_us != IRR_TIME_NEVER && d->lease_expiry_us > now;
}

/**
 * @brief True when an ACK is pending for the device.
 */
bool DeviceSupervisor::hasPendingAck(uint32_t serial) const
{
    const DeviceRecord *d = commissioning_.find(serial);
    return d != nullptr && !d->retired && d->awaiting_ack;
}

/**
 * @brief Check that the VC lease can cover the PC permit plus margins.
 */
bool DeviceSupervisor::permitAllowed(uint32_t vc_serial, irr_time_us pc_permit_us,
                                     irr_time_us margin_us, irr_time_us now) const
{
    const DeviceRecord *d = commissioning_.find(vc_serial);
    if (d == nullptr || d->retired || now < 0 || now == IRR_TIME_NEVER ||
        d->lease_expiry_us == IRR_TIME_NEVER || pc_permit_us <= 0 || margin_us < 0 ||
        pc_permit_us > INT64_MAX - margin_us) {
        return false;
    }
    /* Confirmed remaining VC lease must exceed the PC permit + margins. */
    return d->lease_expiry_us > now &&
           (d->lease_expiry_us - now) >= (pc_permit_us + margin_us);
}

/**
 * @brief Report a reconnection; clears link uncertainty only.
 */
void DeviceSupervisor::reconcileReconnect(uint32_t serial, irr_time_us now)
{
    DeviceRecord *d = commissioning_.find(serial);
    if (d == nullptr || d->retired) {
        return;
    }
    d->link_up = true;
    d->last_heard_us = now;
    d->awaiting_ack = false; /* clears link uncertainty only */
}

/* ------------------------------------------------------------------------- */
/* WateringCoordinator                                                        */
/* ------------------------------------------------------------------------- */

/**
 * @brief Construct a sequencer over the given coordinators.
 */
WateringCoordinator::WateringCoordinator(CommissioningCoordinator &commissioning,
                                         DeviceSupervisor &supervisor)
    : commissioning_(commissioning), supervisor_(supervisor)
{
}

/**
 * @brief Legacy no-time admission form.
 */
bool WateringCoordinator::enqueue(const DeliveryRequest &request)
{
    if (store_ != nullptr) {
        return false; /* durable admission requires an explicit time */
    }
    return enqueue(request, 0);
}

/**
 * @brief Admit and queue a delivery request.
 */
bool WateringCoordinator::enqueue(const DeliveryRequest &request,
                                  irr_time_us now_us, irr_operation_id_t *admitted_id)
{
    last_admission_status_ = IRR_OPERATION_STORE_ERR_STATE;
    if (admitted_id != nullptr) *admitted_id = IRR_OPERATION_ID_NONE;
    if (admissions_frozen_) return false;
    if (request.destination < 0 || request.destination >= kMaxDestinations) {
        return false;
    }
    if (store_fenced_) {
        return false; /* a failed terminal commit requires recovery first */
    }
    if (inhibited_[request.destination] ||
        pcScopeInhibited(request.pc_serial)) {
        return false; /* inhibited destination or shared PC scope */
    }
    if (queue_count_ >= kMaxQueue) {
        return false;
    }
    if (!irr_operation_trigger_valid(request.trigger) ||
        (admission_barrier_ != nullptr && request.trigger != IRR_OP_TRIGGER_MANUAL &&
         request.trigger != IRR_OP_TRIGGER_SCHEDULED && request.trigger != IRR_OP_TRIGGER_MOISTURE) ||
        (request.trigger == IRR_OP_TRIGGER_SCHEDULED && request.civil_close_epoch_s == 0) ||
        request.volume_ul == 0 || request.volume_ul == IRR_OPERATION_VOLUME_UNKNOWN ||
        request.valve_index > IRR_ZONE_PHYSICAL_OUTLET_MAX || request.pc_permit_us <= 0 ||
        request.pc_permit_us > INT64_MAX - kStopMarginUs - kDriftMarginUs - kCommMarginUs ||
        request.deadline <= 0 || request.deadline == IRR_TIME_NEVER ||
        request.window_start_us < 0 || request.window_close_us < 0 ||
        (request.window_start_us != IRR_TIME_NEVER && request.window_close_us != IRR_TIME_NEVER &&
         request.window_close_us < request.window_start_us) ||
        request.civil_open_epoch_s < 0 || request.civil_close_epoch_s < 0 ||
        (request.civil_close_epoch_s == 0 && request.civil_open_epoch_s != 0) ||
        (request.civil_close_epoch_s != 0 && request.civil_close_epoch_s <= request.civil_open_epoch_s) ||
        !withinWindow(request, now_us) || now_us >= request.deadline ||
        !windowFeasible(request, now_us, true)) return false;

    irr_operation_id_t operation_id = IRR_OPERATION_ID_NONE;
    const ZoneBinding *zone = nullptr;
    if (store_ != nullptr) {
        if (!store_->ready) {
            last_admission_status_ = store_->status;
            return false; /* fail closed: no durable admission, no queued work */
        }
        zone = commissioning_.zoneForDestination(request.destination);
        if (zone == nullptr || !bindingMatches(request)) return false;
        irr_operation_admission_t admission{};
        admission.request.trigger = request.trigger;
        admission.request.zone_id = zone->zone_id;
        admission.request.expected_config_revision = request.expected_config_revision;
        admission.request.requested_volume_ul = request.volume_ul;
        admission.request.window_start_us = request.window_start_us;
        admission.request.window_close_us = request.window_close_us;
        admission.request.expiry_us = request.deadline;
        admission.request.civil_open_epoch_s = request.civil_open_epoch_s;
        admission.request.civil_close_epoch_s = request.civil_close_epoch_s;
        admission.request.client_key = request.client_key;
        admission.request.derived_window = request.derived_window;
        admission.binding = zone->target;
        if (admission.request.expiry_us == IRR_TIME_NEVER ||
            admission.request.expiry_us <= now_us) {
            return false; /* no usable idempotency/dispatch window */
        }
        if (irr_operation_client_key_valid(&request.client_key)) {
            irr_operation_store_entry_t retained{};
            const auto found = irr_operation_store_lookup_key(store_, &admission.request, &retained);
            if (found == IRR_OPERATION_STORE_OK) {
                last_admission_status_ = IRR_OPERATION_STORE_DUPLICATE;
                return false; /* never publish a retry to FIFO */
            }
            if (found != IRR_OPERATION_STORE_ERR_KEY_NOT_RETAINED) {
                last_admission_status_ = found;
                return false;
            }
        }
        /* Preflight the shared ledger before persisting any local occurrence
         * claim or moisture debit. Only ADMIT allocates/reserves the real ID. */
        last_admission_status_ = irr_operation_store_check_budget(store_, &admission, now_us);
        if (last_admission_status_ != IRR_OPERATION_STORE_OK)
            return false;
        last_admission_status_ = IRR_OPERATION_STORE_ERR_STATE;
        uint64_t local_policy_debit = 0;
        if (admission_barrier_ != nullptr &&
            !admission_barrier_(admission_ctx_, request, now_us, local_policy_debit)) return false;
        const auto admitted = irr_operation_store_admit(store_, &admission, now_us, &operation_id,
                                                        nullptr);
        if (admitted != IRR_OPERATION_STORE_OK) {
            last_admission_status_ = admitted;
            if (admitted != IRR_OPERATION_STORE_DUPLICATE && admission_barrier_ != nullptr) {
                /* A policy claim/debit may already be durable. Never guess a
                 * rollback or let queued outputs escape the failed boundary. */
                store_fenced_ = true;
                irr_operation_store_suspend_run(store_);
            }
            return false;
        }
    } else {
        uint64_t reserved = 0;
        if (admission_barrier_ != nullptr &&
            !admission_barrier_(admission_ctx_, request, now_us, reserved)) return false;
        if (next_operation_id_ == IRR_OPERATION_ID_NONE) return false;
        operation_id = next_operation_id_++;
    }

    size_t tail = (queue_head_ + queue_count_) % kMaxQueue;
    queue_[tail] = request;
    if (zone != nullptr) queue_[tail].zone_id = zone->zone_id;
    queue_[tail].operation_id = operation_id;
    pc_of_destination_[request.destination] = request.pc_serial;
    queue_count_++;
    if (admitted_id != nullptr) *admitted_id = operation_id;
    last_admission_status_ = IRR_OPERATION_STORE_OK;
    return true;
}

/**
 * @brief Check necessary temporal capacity for a request.
 */
bool WateringCoordinator::windowFeasible(const DeliveryRequest &request,
                                         irr_time_us now, bool include_queue) const
{
    if (request.window_close_us == IRR_TIME_NEVER && request.civil_close_epoch_s == 0)
        return true;
    irr_time_us finish = completionBound(request, now);
    if (finish == IRR_TIME_NEVER || finish > request.window_close_us) return false;
    irr_time_us start = now;
    if (include_queue) {
        if (phase_ != DeliveryPhase::Idle && phase_ != DeliveryPhase::Done) {
            irr_time_us release = completionBound(active_, now);
            if (release == IRR_TIME_NEVER) return false;
            if (release > start) start = release;
        }
        for (size_t i = 0; i < queue_count_; ++i) {
            const DeliveryRequest &queued = queue_[(queue_head_ + i) % kMaxQueue];
            irr_time_us release = completionBound(queued, now);
            if (release == IRR_TIME_NEVER) return false;
            if (release > start) start = release;
        }
    }
    return start < request.deadline && request.pc_permit_us > 0 &&
           (request.permit_until_deadline || request.pc_permit_us <= request.deadline - start);
}

/**
 * @brief True when the request matches its destination's zone binding.
 */
bool WateringCoordinator::bindingMatches(const DeliveryRequest &request) const
{
    const ZoneBinding *z = commissioning_.zoneForDestination(request.destination);
    if (z == nullptr || (request.zone_id != IRR_ZONE_ID_NONE && request.zone_id != z->zone_id) ||
        z->target.pc_serial != request.pc_serial || z->target.vc_serial != request.vc_serial ||
        z->target.physical_outlet != request.valve_index) return false;
    const DeviceRecord *pc = commissioning_.find(z->target.pc_serial);
    const DeviceRecord *vc = z->target.vc_serial == 0u ? nullptr :
        commissioning_.find(z->target.vc_serial);
    return pc != nullptr && !pc->retired && pc->role == DeviceRole::Pc && pc->armed &&
        supervisor_.reachable(pc->serial) && (z->target.vc_serial == 0u ||
        (vc != nullptr && !vc->retired && vc->role == DeviceRole::Vc && vc->armed &&
         vc->destination == z->destination && supervisor_.reachable(vc->serial)));
}

/**
 * @brief Initialize per-delivery state for a new active request.
 */
void WateringCoordinator::beginActive(const DeliveryRequest &request)
{
    active_ = request;
    vc_opened_ = false;
    pc_started_ = false;
    active_dispatch_intent_ = false;
    active_dose_complete_ = false;
    active_pc_fault_ = false;
    active_stop_confirmed_ = false;
    active_cancel_requested_ = false;
    active_terminal_meter_valid_ = false;
    pc_stop_requested_us_ = IRR_TIME_NEVER;
    vc_close_requested_us_ = IRR_TIME_NEVER;
    active_measured_ul_ = 0;
    active_measured_observed_ = false;
    active_isolation_quality_ = (uint8_t)IRR_ISOLATION_NONE;
    flow_stop_confirmed_us_ = IRR_TIME_NEVER;
    flow_electrical_confirmed_us_ = IRR_TIME_NEVER;
    flow_last_sampled_us_ = IRR_TIME_NEVER;
    flow_quiet_started_us_ = IRR_TIME_NEVER;
    flow_last_pulses_ = 0;
    flow_failed_ = false;
}

bool WateringCoordinator::configureFlowObservation(irr_time_us quiet_us, irr_time_us max_age_us,
                                                   bool meter_qualified)
{
    if ((store_ != nullptr && store_->journal.media != nullptr) || active() || hasQueuedWork()) return false;
    if (quiet_us <= 0 || quiet_us == IRR_TIME_NEVER || max_age_us <= 0 ||
        max_age_us == IRR_TIME_NEVER || quiet_us >= IRR_TIME_NEVER - max_age_us) return false;
    if (flow_observation_configured_)
        return flow_quiet_us_ == quiet_us && flow_max_age_us_ == max_age_us &&
               common_meter_qualified_ == meter_qualified;
    flow_observation_configured_ = true;
    flow_quiet_us_ = quiet_us;
    flow_max_age_us_ = max_age_us;
    common_meter_qualified_ = meter_qualified;
    return true;
}

void WateringCoordinator::noteStopConfirmed(irr_time_us now)
{
    if (!active_stop_confirmed_) flow_stop_confirmed_us_ = now;
    active_stop_confirmed_ = true;
}

WateringCoordinator::FlowQuiet WateringCoordinator::observeFlowQuiet(
    irr_time_us now, const Feedback &fb, bool electrical_confirmed)
{
    if (!flow_observation_configured_ || !common_meter_qualified_ ||
        !active_stop_confirmed_) return FlowQuiet::Unknown;
    if (electrical_confirmed && flow_electrical_confirmed_us_ == IRR_TIME_NEVER)
        flow_electrical_confirmed_us_ = now;
    const auto fail = [this]() {
        flow_failed_ = true;
        inhibitUnconfirmedStopScope();
        return FlowQuiet::Unknown;
    };
    if (flow_failed_) return FlowQuiet::Unknown;
    if (now < 0 || now == IRR_TIME_NEVER || now < flow_stop_confirmed_us_) return fail();
    if (flow_electrical_confirmed_us_ != IRR_TIME_NEVER) {
        const irr_time_us bound = irr_time_add_us(flow_electrical_confirmed_us_, flow_quiet_us_ + flow_max_age_us_);
        if (bound == IRR_TIME_NEVER || now >= bound) return fail();
    }
    const irr_time_us sample = fb.common_flow_sampled_us;
    for (const auto &certificate : quiescence_) {
        const auto &session = certificate.session;
        if (session.pc_serial != active_.pc_serial || session.domain == 0) continue;
        if (!session.qualified || session.sampled_us > now) return fail();
        if (fb.common_flow_validity == IRR_VALIDITY_VALID &&
            (session.sampled_us != sample || session.flow_pulses != fb.common_flow_pulses))
            return FlowQuiet::Pending;
    }
    if (fb.common_flow_validity != IRR_VALIDITY_VALID) {
        if (fb.common_flow_validity != IRR_VALIDITY_UNKNOWN) return fail();
    } else if (sample < 0 || sample == IRR_TIME_NEVER || sample > now) {
        return fail();
    } else if (sample >= flow_stop_confirmed_us_) {
        if (flow_last_sampled_us_ != IRR_TIME_NEVER &&
            (sample < flow_last_sampled_us_ || fb.common_flow_pulses != flow_last_pulses_ ||
             sample - flow_last_sampled_us_ > flow_max_age_us_))
            return fail(); /* includes increment, wrap and conflicting repeats */
        if (now - sample <= flow_max_age_us_) {
            const bool advancing = flow_last_sampled_us_ == IRR_TIME_NEVER || sample > flow_last_sampled_us_;
            if (advancing) {
                flow_last_sampled_us_ = sample;
                flow_last_pulses_ = fb.common_flow_pulses;
            }
            if (electrical_confirmed && sample >= flow_electrical_confirmed_us_) {
                if (flow_quiet_started_us_ == IRR_TIME_NEVER) flow_quiet_started_us_ = sample;
                else if (sample - flow_quiet_started_us_ >= flow_quiet_us_) {
                    for (auto &certificate : quiescence_) {
                        if (certificate.session.pc_serial != active_.pc_serial ||
                            !certificate.session.qualified || quiescence_contradiction_ ||
                            certificate.session.sampled_us != sample ||
                            certificate.session.flow_pulses != fb.common_flow_pulses) continue;
                        certificate.observed_us = sample;
                        certificate.pulses = fb.common_flow_pulses;
                        certificate.basis = IRR_OPERATION_STORE_QUIESCENCE_STOP_FLOW;
                        certificate.valid = true;
                    }
                    return FlowQuiet::Proven;
                }
            }
        }
    }
    return FlowQuiet::Pending;
}

/**
 * @brief Update the measured volume from feedback.
 *
 * Only explicitly valid readings count; absent or invalid feedback never
 * erases an earlier observation.
 *
 */
void WateringCoordinator::noteMeasuredVolume(const Feedback &fb)
{
    /* Only an explicitly valid reading is a measurement. Missing, invalid or
     * unknown feedback must not be turned into zero volume, and a later absent
     * reading must not erase an earlier observation. */
    if (fb.pc_dose_validity != IRR_VALIDITY_VALID ||
        fb.pc_dose_ul == IRR_OPERATION_VOLUME_UNKNOWN) {
        return;
    }
    active_measured_observed_ = true;
    /* An intermediate sample is a lower bound, not a qualified final total. */
    if (fb.pc_terminal && fb.pc_dose_ul >= active_measured_ul_) {
        active_terminal_meter_valid_ = true;
    }
    if (fb.pc_dose_ul > active_measured_ul_) {
        active_measured_ul_ = fb.pc_dose_ul;
    }
}

/**
 * @brief Record the first PC-stop request instant.
 */
void WateringCoordinator::notePcStopRequested(irr_time_us now)
{
    if (pc_stop_requested_us_ == IRR_TIME_NEVER) {
        pc_stop_requested_us_ = now;
    }
}

/**
 * @brief True when the PC-stop wait window elapsed or the link is lost.
 */
bool WateringCoordinator::pcStopWaitExhausted(irr_time_us now) const
{
    if (pc_stop_requested_us_ == IRR_TIME_NEVER) {
        return false; /* no stop request issued yet */
    }
    if (!supervisor_.reachable(active_.pc_serial)) {
        return true; /* the PC cannot confirm its terminal state any more */
    }
    return irr_time_between(pc_stop_requested_us_, now) >=
           kPcTerminalTimeoutUs;
}

/**
 * @brief Record the first VC-close request instant.
 */
void WateringCoordinator::noteVcCloseRequested(irr_time_us now)
{
    if (vc_close_requested_us_ == IRR_TIME_NEVER) {
        vc_close_requested_us_ = now;
    }
}

/**
 * @brief True when the VC-close wait window elapsed or the link is lost.
 */
bool WateringCoordinator::vcCloseWaitExhausted(irr_time_us now) const
{
    if (vc_close_requested_us_ == IRR_TIME_NEVER) {
        return false; /* no close request issued yet */
    }
    if (!supervisor_.reachable(active_.vc_serial)) {
        return true; /* the VC cannot confirm its closed position any more */
    }
    return irr_time_between(vc_close_requested_us_, now) >=
           kVcCloseTimeoutUs;
}

/**
 * @brief Inhibit the active PC scope when the pump stop is unconfirmed.
 */
void WateringCoordinator::inhibitUnconfirmedStopScope()
{
    if (active_.destination < 0 || active_.destination >= kMaxDestinations ||
        pc_of_destination_[active_.destination] == 0u) {
        /* The active PC binding is unknown, so the shared hazard scope cannot
         * be narrowed safely. */
        inhibitAllDestinations();
        return;
    }
    inhibitDestination(active_.destination);
}

/**
 * @brief Durably record a dispatch intent when a store is attached.
 */
bool WateringCoordinator::recordDispatchIntent(irr_operation_phase_t phase,
                                               irr_time_us now)
{
    invalidateQuiescence();
    QuiescenceCertificate *scope = nullptr;
    for (auto &certificate : quiescence_)
        if (certificate.session.pc_serial == active_.pc_serial) scope = &certificate;
    if (scope == nullptr)
        for (auto &certificate : quiescence_)
            if (certificate.session.pc_serial == 0) { scope = &certificate; break; }
    if (scope != nullptr) {
        scope->session.pc_serial = active_.pc_serial;
        scope->basis = 0;
        DispatchedSession *history = nullptr;
        for (auto &entry : dispatched_sessions_) {
            if (entry.pc_serial == active_.pc_serial && entry.domain == scope->session.domain) {
                history = &entry; break;
            }
            if (history == nullptr && entry.pc_serial == 0) history = &entry;
        }
        if (history != nullptr) {
            history->pc_serial = active_.pc_serial;
            history->domain = scope->session.domain;
            if (scope->session.generation > history->generation)
                history->generation = scope->session.generation;
        } else bootstrap_history_full_ = true; /* Bounded memory fails closed, not forgetful. */
    } else {
        bootstrap_history_full_ = true;
    }
    if (store_ == nullptr) {
        return true;
    }
    if (store_fenced_ || !store_->ready ||
        !irr_operation_id_valid(active_.operation_id)) {
        return false;
    }
    if (irr_operation_store_dispatch_intent(store_, active_.operation_id, phase,
                                            now, nullptr) !=
        IRR_OPERATION_STORE_OK) {
        return false;
    }
    active_dispatch_intent_ = true;
    return true;
}

/**
 * @brief Durably record a terminal outcome.
 */
bool WateringCoordinator::recordTerminal(irr_operation_outcome_t outcome,
                                         irr_time_us now,
                                         uint8_t isolation_quality)
{
    if (store_ == nullptr || !irr_operation_id_valid(active_.operation_id)) {
        return true;
    }
    if (outcome == IRR_OP_OUTCOME_SUCCESS &&
        (!active_dispatch_intent_ || active_pc_fault_ || !active_stop_confirmed_ ||
         !active_terminal_meter_valid_ || active_measured_ul_ < active_.volume_ul ||
         isolation_quality == (uint8_t)IRR_ISOLATION_NONE)) {
        outcome = IRR_OP_OUTCOME_UNCERTAIN;
    }
    if (outcome == IRR_OP_OUTCOME_UNCERTAIN && !active_dispatch_intent_) {
        outcome = IRR_OP_OUTCOME_CANCELLED;
    }
    if (outcome == IRR_OP_OUTCOME_UNCERTAIN && active_cancel_requested_ &&
        active_stop_confirmed_ && active_terminal_meter_valid_ && !active_pc_fault_ &&
        isolation_quality != (uint8_t)IRR_ISOLATION_NONE) {
        outcome = IRR_OP_OUTCOME_CANCELLED;
    }
    const bool measured_known =
        active_measured_observed_ ||
        (!pc_started_ && !active_dispatch_intent_);
    const bool destination_known = !active_dispatch_intent_;
    const bool unresolved_flow =
        (pc_started_ && !active_stop_confirmed_) ||
        (active_dispatch_intent_ && !active_terminal_meter_valid_) ||
        (active_dispatch_intent_ && isolation_quality != (uint8_t)IRR_ISOLATION_HYDRAULIC) ||
        (vc_opened_ && isolation_quality == (uint8_t)IRR_ISOLATION_NONE);
    if (active_dispatch_intent_ && isolation_quality != (uint8_t)IRR_ISOLATION_HYDRAULIC)
        outcome = IRR_OP_OUTCOME_UNCERTAIN;

    irr_operation_result_t result{};
    result.id = active_.operation_id;
    result.outcome = outcome;
    result.rejection = IRR_OP_REJECT_NONE;
    result.isolation_quality = isolation_quality;
    result.common_meter_ul = measured_known ? active_measured_ul_
                                            : IRR_OPERATION_VOLUME_UNKNOWN;
    result.estimated_destination_ul =
        destination_known ? 0u : IRR_OPERATION_VOLUME_UNKNOWN;
    result.uncertain_ul = 0u;
    if (outcome == IRR_OP_OUTCOME_UNCERTAIN &&
        (unresolved_flow || !measured_known)) {
        result.uncertain_ul = IRR_OPERATION_VOLUME_UNKNOWN;
    }
    result.finished_us = now;
    result.meter_qualified = common_meter_qualified_ && active_terminal_meter_valid_;
    if (irr_operation_store_finish(store_, &result, nullptr) !=
        IRR_OPERATION_STORE_OK) {
        /* The terminal outcome is not durable. Stop admitting or dispatching
         * until recovery; queued work must not silently start behind it. */
        store_fenced_ = true;
        queue_head_ = 0;
        queue_count_ = 0;
        return false;
    }
    return true;
}

/**
 * @brief Durably finish a queued cancellation.
 */
bool WateringCoordinator::finishQueuedCancellation(const DeliveryRequest &r,
                                                   irr_time_us now,
                                                   irr_operation_rejection_t reason)
{
    if (!irr_operation_id_valid(r.operation_id)) {
        /* Corrupt queue identity: no terminal outcome can be attributed. */
        store_fenced_ = true;
        queue_head_ = 0;
        queue_count_ = 0;
        return false;
    }
    if (store_ == nullptr) {
        /* Volatile host-harness path only: no durable terminal exists, so a
         * true stopOperation() result is not a completion guarantee. The
         * product CcuRuntime always attaches a store. */
        return true;
    }
    if (!store_->ready) {
        /* An attached store is the authoritative durable record. If it cannot
         * accept the cancellation, removing the entry would silently lose the
         * terminal outcome. Fence admission and drop the queue instead. */
        store_fenced_ = true;
        queue_head_ = 0;
        queue_count_ = 0;
        return false;
    }
    irr_operation_result_t result{};
    result.id = r.operation_id;
    result.outcome = IRR_OP_OUTCOME_CANCELLED;
    result.rejection = reason;
    result.isolation_quality = (uint8_t)IRR_ISOLATION_NONE;
    result.finished_us = now;
    if (irr_operation_store_finish(store_, &result, nullptr) !=
        IRR_OPERATION_STORE_OK) {
        /* A cancellation whose terminal record cannot be written is
         * ambiguous; fence admission and stop dequeuing work. */
        store_fenced_ = true;
        queue_head_ = 0;
        queue_count_ = 0;
        return false;
    }
    return true;
}

void WateringCoordinator::expireQueued(irr_time_us now, int64_t civil_epoch_s)
{
    if (now < 0 || now == IRR_TIME_NEVER || store_fenced_) return;
    for (size_t i = 0; i < queue_count_;) {
        const DeliveryRequest &r = queue_[(queue_head_ + i) % kMaxQueue];
        irr_operation_rejection_t reason = IRR_OP_REJECT_NONE;
        if (now >= r.deadline) reason = IRR_OP_REJECT_EXPIRED;
        else if ((r.window_close_us != IRR_TIME_NEVER && now >= r.window_close_us) ||
                 (r.civil_close_epoch_s != 0 && civil_epoch_s >= r.civil_close_epoch_s))
            reason = IRR_OP_REJECT_WINDOW;
        if (reason == IRR_OP_REJECT_NONE) {
            ++i;
            continue;
        }
        if (!finishQueuedCancellation(r, now, reason)) {
            /* The journal may contain an unconfirmed terminal. Never dispatch
             * behind it, and stop active hydraulics through the safety path. */
            abortAll(now);
            return;
        }
        for (size_t j = i; j + 1u < queue_count_; ++j)
            queue_[(queue_head_ + j) % kMaxQueue] = queue_[(queue_head_ + j + 1u) % kMaxQueue];
        queue_[(queue_head_ + queue_count_ - 1u) % kMaxQueue] = DeliveryRequest{};
        --queue_count_;
    }
}

/**
 * @brief Cancel all queued work.
 */
void WateringCoordinator::cancelQueued(irr_time_us now)
{
    while (queue_count_ > 0) {
        DeliveryRequest r = queue_[queue_head_];
        if (!finishQueuedCancellation(r, now)) {
            return;
        }
        queue_head_ = (queue_head_ + 1) % kMaxQueue;
        queue_count_--;
    }
}

/**
 * @brief Cancel one queued operation by id.
 */
bool WateringCoordinator::cancelQueuedOperation(irr_operation_id_t id,
                                                 irr_time_us now)
{
    if (!irr_operation_id_valid(id) || now < 0 || now == IRR_TIME_NEVER) return false;
    size_t found = queue_count_;
    for (size_t i = 0; i < queue_count_; i++) {
        size_t idx = (queue_head_ + i) % kMaxQueue;
        if (queue_[idx].operation_id == id) {
            found = i;
            break;
        }
    }
    if (found == queue_count_) {
        return false;
    }

    size_t idx = (queue_head_ + found) % kMaxQueue;
    DeliveryRequest target = queue_[idx];
    if (!finishQueuedCancellation(target, now)) {
        return false;
    }

    /* Close the gap without reordering the remaining FIFO entries. */
    for (size_t i = found; i + 1u < queue_count_; i++) {
        size_t dst = (queue_head_ + i) % kMaxQueue;
        size_t src = (queue_head_ + i + 1u) % kMaxQueue;
        queue_[dst] = queue_[src];
    }
    size_t tail = (queue_head_ + queue_count_ - 1u) % kMaxQueue;
    queue_[tail] = DeliveryRequest{};
    queue_count_--;
    return true;
}

/**
 * @brief Stop the operation identified by @p id.
 *                cancellation was committed.
 */
bool WateringCoordinator::stopOperation(irr_operation_id_t id,
                                        irr_time_us now_us)
{
    if (!irr_operation_id_valid(id)) {
        return false;
    }

    if (phase_ != DeliveryPhase::Idle && phase_ != DeliveryPhase::Done &&
        active_.operation_id == id) {
        if (phase_ == DeliveryPhase::PrepareVc || phase_ == DeliveryPhase::AwaitVcAck ||
            phase_ == DeliveryPhase::StartPc || phase_ == DeliveryPhase::Delivering) {
            active_cancel_requested_ = true;
            phase_ = DeliveryPhase::Aborting;
        }
        return true;
    }

    return cancelQueuedOperation(id, now_us);
}

/**
 * @brief Enter the abort sequence for the active operation.
 */
void WateringCoordinator::abortActive()
{
    if (phase_ == DeliveryPhase::Idle || phase_ == DeliveryPhase::Done ||
        phase_ == DeliveryPhase::Aborted) {
        return; /* nothing active to stop */
    }
    phase_ = DeliveryPhase::Aborting;
}

/**
 * @brief Safety-wide STOP_ALL: suspend the run and stop all work.
 */
void WateringCoordinator::abortAll(irr_time_us now)
{
    invalidateQuiescence();
    (void)irr_operation_store_suspend_run_durable(store_, now);
    stopForSafety(now);
}

/**
 * @brief Cancel queued work and abort the active operation.
 */
void WateringCoordinator::stopForSafety(irr_time_us now)
{
    abortActive();
    cancelQueued(now); /* failures cannot leave the active phase eligible */
}

/**
 * @brief Legacy spelling of abortAll().
 */
void WateringCoordinator::abort(irr_time_us now)
{
    abortAll(now);
}

/**
 * @brief Report a device reconnection to the supervisor.
 */
void WateringCoordinator::reconcileReconnect(uint32_t serial, irr_time_us now)
{
    supervisor_.reconcileReconnect(serial, now);
}

/**
 * @brief Inhibit a destination and its shared hydraulic scope.
 */
void WateringCoordinator::inhibitDestination(int destination)
{
    invalidateQuiescence();
    if (destination < 0 || destination >= kMaxDestinations) {
        return;
    }
    inhibited_[destination] = true;
    /* Scoped inhibition (F43): a shared hydraulic hazard (e.g., uncertain VC
     * closure) inhibits every destination on the same PC, not just the
     * originating one. */
    uint32_t pc = pc_of_destination_[destination];
    if (pc != 0u) {
        for (int i = 0; i < kMaxDestinations; i++) {
            if (pc_of_destination_[i] == pc) {
                inhibited_[i] = true;
            }
        }
    }
}

/**
 * @brief True when a destination is inhibited.
 */
bool WateringCoordinator::isInhibited(int destination) const
{
    return destination >= 0 && destination < kMaxDestinations &&
           inhibited_[destination];
}

/**
 * @brief True when any inhibited destination belongs to @p pc_serial.
 */
bool WateringCoordinator::pcScopeInhibited(uint32_t pc_serial) const
{
    if (pc_serial == 0u) {
        return false;
    }
    for (int i = 0; i < kMaxDestinations; i++) {
        if (inhibited_[i] && pc_of_destination_[i] == pc_serial) {
            return true;
        }
    }
    return false;
}

/**
 * @brief Inhibit every destination (fail closed).
 */
void WateringCoordinator::inhibitAllDestinations()
{
    invalidateQuiescence();
    for (int i = 0; i < kMaxDestinations; i++) {
        inhibited_[i] = true;
    }
}

/**
 * @brief Clear inhibition for one destination.
 */
void WateringCoordinator::clearInhibition(int destination)
{
    if (destination >= 0 && destination < kMaxDestinations) {
        inhibited_[destination] = false;
    }
}

/**
 * @brief Volume accounted for a destination.
 */
uint64_t WateringCoordinator::volumeAccounted(int destination) const
{
    if (destination < 0 || destination >= kMaxDestinations) {
        return 0;
    }
    return accounted_ul_[destination];
}

/**
 * @brief Lease duration required for a delivery.
 */
irr_time_us WateringCoordinator::leaseFor(const DeliveryRequest &r)
{
    return r.pc_permit_us + kStopMarginUs + kDriftMarginUs + kCommMarginUs;
}

/**
 * @brief Build a VC-open command and record its lease.
 */
WcCommand WateringCoordinator::openVc(const DeliveryRequest &r, irr_time_us now)
{
    irr_time_us lease = leaseFor(r);
    supervisor_.setLease(r.vc_serial, irr_time_add_us(now, lease));
    return WcCommand{WcCmdKind::VcOpen, r.vc_serial, lease};
}

/**
 * @brief Advance one sequencing step.
 */
void WateringCoordinator::invalidateQuiescence()
{
    for (auto &certificate : quiescence_) certificate.valid = false;
}

bool WateringCoordinator::noteFreshSession(const FreshSessionEvidence &e)
{
    if (e.pc_serial == 0 || !flow_observation_configured_ || !common_meter_qualified_) return false;
    const auto *device = commissioning_.find(e.pc_serial);
    if (device == nullptr || device->retired || device->role != DeviceRole::Pc) return false;
    QuiescenceCertificate *slot = nullptr;
    for (auto &certificate : quiescence_) {
        if (certificate.session.pc_serial == e.pc_serial) { slot = &certificate; break; }
        if (slot == nullptr && certificate.session.pc_serial == 0) slot = &certificate;
    }
    if (slot == nullptr) return false;
    const auto old = slot->session;
    if (!e.qualified || e.domain == 0 || e.generation == 0 ||
        e.sampled_us < 0 || e.sampled_us == IRR_TIME_NEVER) {
        slot->valid = false;
        slot->session.qualified = false;
        if (active_.pc_serial == e.pc_serial) {
            flow_failed_ = true;
            active_terminal_meter_valid_ = false;
            stopForSafety(old.sampled_us == IRR_TIME_NEVER ? 0 : old.sampled_us);
        }
        return false;
    }
    const bool same = old.domain == e.domain && old.generation == e.generation;
    bool known_dispatch = bootstrap_history_full_;
    for (auto &entry : dispatched_sessions_) {
        if (entry.pc_serial != e.pc_serial) continue;
        if (entry.domain == 0) { entry.domain = e.domain; entry.generation = e.generation; }
        if (entry.domain == e.domain && e.generation <= entry.generation) known_dispatch = true;
    }
    if ((old.domain == e.domain && e.generation < old.generation) ||
        (old.sampled_us != IRR_TIME_NEVER && e.sampled_us < old.sampled_us)) {
        slot->valid = false;
        quiescence_contradiction_ = true;
        admissions_frozen_ = true;
        stopForSafety(e.sampled_us);
        return false;
    }
    if (!same) {
        slot->valid = false;
        slot->basis = 0;
        if (active_.pc_serial == e.pc_serial) {
            const bool interrupted = pc_started_ || flow_stop_confirmed_us_ != IRR_TIME_NEVER;
            active_stop_confirmed_ = false;
            active_terminal_meter_valid_ = false;
            flow_stop_confirmed_us_ = IRR_TIME_NEVER;
            flow_electrical_confirmed_us_ = IRR_TIME_NEVER;
            flow_last_sampled_us_ = IRR_TIME_NEVER;
            flow_quiet_started_us_ = IRR_TIME_NEVER;
            flow_last_pulses_ = 0;
            /* Keep existing failure and STOP/CLOSE deadlines bounded. */
            if (interrupted && active() && phase_ != DeliveryPhase::Done) {
                flow_failed_ = true;
                active_pc_fault_ = true;
                active_dose_complete_ = false;
                stopForSafety(e.sampled_us);
            }
        }
    }
    const bool contradiction = same && old.sampled_us != IRR_TIME_NEVER &&
        (e.sampled_us < old.sampled_us ||
         (e.sampled_us == old.sampled_us && e.flow_pulses != old.flow_pulses) ||
         (slot->basis != 0 && e.flow_pulses != slot->pulses));
    if (contradiction) {
        slot->valid = false;
        quiescence_contradiction_ = true;
        admissions_frozen_ = true;
        if (active_.pc_serial == e.pc_serial) {
            flow_failed_ = true;
            active_terminal_meter_valid_ = false;
            stopForSafety(e.sampled_us);
        }
        return false;
    }
    const bool renew = same && slot->valid &&
        e.sampled_us > old.sampled_us && e.flow_pulses == slot->pulses &&
        e.sampled_us >= slot->observed_us &&
        e.sampled_us - slot->observed_us <= flow_max_age_us_ &&
        e.sampled_us - old.sampled_us <= flow_max_age_us_;
    if (same && slot->valid && e.sampled_us - slot->observed_us > flow_max_age_us_)
        slot->valid = false;
    slot->session = e;
    if (renew) slot->observed_us = e.sampled_us;
    if (e.bootstrap_zero && !known_dispatch && !quiescence_contradiction_ &&
        (!same || slot->basis == 0 || slot->valid)) {
        slot->observed_us = e.sampled_us;
        slot->pulses = e.flow_pulses;
        slot->basis = IRR_OPERATION_STORE_QUIESCENCE_BOOTSTRAP;
        slot->valid = true;
    }
    return true;
}

bool WateringCoordinator::quiescenceCertificate(uint32_t pc, irr_time_us now,
                                               QuiescenceCertificate &out)
{
    out = QuiescenceCertificate{};
    for (auto &certificate : quiescence_) {
        if (certificate.session.pc_serial != pc) continue;
        if (quiescence_contradiction_ || !certificate.valid || !certificate.session.qualified || now < 0 ||
            now == IRR_TIME_NEVER || certificate.observed_us > now ||
            certificate.session.sampled_us > now ||
            now - certificate.observed_us > flow_max_age_us_ ||
            now - certificate.session.sampled_us > flow_max_age_us_ || pcScopeInhibited(pc)) {
            certificate.valid = false;
            return false;
        }
        out = certificate;
        return true;
    }
    return false;
}

WcCommand WateringCoordinator::step(irr_time_us now, const Feedback &fb, int64_t civil_epoch_s)
{
    for (auto &certificate : quiescence_) {
        if (!certificate.valid) continue;
        if (now < 0 || now == IRR_TIME_NEVER || certificate.observed_us > now ||
            certificate.session.sampled_us > now ||
            now - certificate.observed_us > flow_max_age_us_ ||
            now - certificate.session.sampled_us > flow_max_age_us_ ||
            fb.pc_fault || fb.vc_open_ack ||
            (fb.common_flow_validity == IRR_VALIDITY_VALID &&
             fb.common_flow_sampled_us >= certificate.observed_us &&
             (fb.common_flow_sampled_us > now ||
              fb.common_flow_pulses != certificate.pulses)) ||
            (fb.common_flow_validity != IRR_VALIDITY_VALID &&
             fb.common_flow_validity != IRR_VALIDITY_UNKNOWN)) certificate.valid = false;
    }
    const bool recovery_required = store_ != nullptr && irr_operation_store_recovery_required(store_);
    if (store_ != nullptr && (recovery_required || irr_operation_store_control_suspended(store_))) {
        /* Missing startup media is not itself a historical hydraulic fault.
         * Still abort work, without permanently poisoning clean commissioning. */
        if (recovery_required && (store_->ready || store_->recovery_latched)) inhibitAllDestinations();
        stopForSafety(now); /* cancellation may fail; active stop/isolation still runs */
    }
    expireQueued(now, civil_epoch_s);
    if (phase_ == DeliveryPhase::Idle && queue_count_ > 0 && !store_fenced_) {
        DeliveryRequest next = queue_[queue_head_];
        queue_head_ = (queue_head_ + 1) % kMaxQueue;
        queue_count_--;
        beginActive(next);
        phase_ = DeliveryPhase::PrepareVc;
    }

    if (active_.permit_until_deadline &&
        (phase_ == DeliveryPhase::PrepareVc || phase_ == DeliveryPhase::AwaitVcAck ||
         phase_ == DeliveryPhase::StartPc)) {
        /* Setup/queue time consumes the original budget. Never enlarge a grant,
         * move a deadline, or change a permit after PC dispatch. Invalid/expired
         * instants leave no grant and are rejected by the phase's safety gates. */
        irr_time_us end = active_.deadline;
        if (active_.window_close_us < end) end = active_.window_close_us;
        if (now < 0 || now == IRR_TIME_NEVER || end <= now) active_.pc_permit_us = 0;
        else if (active_.pc_permit_us > end - now) active_.pc_permit_us = end - now;
    }

    switch (phase_) {
    case DeliveryPhase::Idle:
        return WcCommand{};

    case DeliveryPhase::PrepareVc: {
        const DeliveryRequest &r = active_;
        /* Inhibition can change while a request is queued: revalidate before
         * the first irreversible hydraulic command. */
        if (inhibited_[r.destination] || !withinWindow(r, now) ||
            !windowFeasible(r, now, false) || !withinCivilWindow(r, civil_epoch_s, now) ||
            (store_ != nullptr && !bindingMatches(r))) {
            phase_ = DeliveryPhase::Aborted;
            return WcCommand{};
        }
        if (now >= r.deadline) {
            phase_ = DeliveryPhase::Aborted;
            return WcCommand{};
        }
        /* VC-less line (D10): no valve to open — the PC's own line valve meters
         * the flow, so skip straight to PC start. */
        if (r.vc_serial == 0) {
            phase_ = DeliveryPhase::StartPc;
            return WcCommand{};
        }
        DeviceRecord *vc = commissioning_.find(r.vc_serial);
        if (vc == nullptr || !vc->armed) {
            phase_ = DeliveryPhase::Aborted;
            return WcCommand{};
        }
        if (!supervisor_.reachable(r.vc_serial)) {
            phase_ = DeliveryPhase::Aborted;
            return WcCommand{};
        }
        /* First irreversible hydraulic command: the intent must be durable. */
        if (irr_time_add_us(now, leaseFor(r)) == IRR_TIME_NEVER) {
            phase_ = DeliveryPhase::Aborted;
            return WcCommand{};
        }
        if (!recordDispatchIntent(IRR_OP_PHASE_OPENING, now)) {
            phase_ = DeliveryPhase::Aborted;
            return WcCommand{};
        }
        WcCommand cmd = openVc(r, now);
        vc_opened_ = true;
        phase_ = DeliveryPhase::AwaitVcAck;
        return cmd;
    }

    case DeliveryPhase::AwaitVcAck: {
        const DeliveryRequest &r = active_;
        if (now >= r.deadline || !withinWindow(r, now) ||
            !windowFeasible(r, now, false) || !withinCivilWindow(r, civil_epoch_s, now) ||
            (store_ != nullptr && !bindingMatches(r))) {
            /* The open command is irreversible once issued: close the VC before
             * recording the terminal result, and never start the PC late. */
            phase_ = vc_opened_ ? DeliveryPhase::Aborting
                               : DeliveryPhase::Aborted;
            if (vc_opened_) {
                noteVcCloseRequested(now);
                return WcCommand{WcCmdKind::VcClose, r.vc_serial, 0};
            }
            return WcCommand{};
        }
        if (fb.vc_open_ack) {
            irr_time_us margin = kStopMarginUs + kDriftMarginUs;
            if (!supervisor_.permitAllowed(r.vc_serial, r.pc_permit_us, margin,
                                           now)) {
                /* Lease too short: renew before granting the PC permit. */
                irr_time_us lease = leaseFor(r);
                irr_time_us expiry = irr_time_add_us(now, lease);
                if (expiry == IRR_TIME_NEVER) {
                    phase_ = DeliveryPhase::Aborting;
                    noteVcCloseRequested(now);
                    return WcCommand{WcCmdKind::VcClose, r.vc_serial, 0};
                }
                supervisor_.setLease(r.vc_serial, expiry);
                return WcCommand{WcCmdKind::VcRenew, r.vc_serial, lease};
            }
            phase_ = DeliveryPhase::StartPc;
            return WcCommand{};
        }
        if (!supervisor_.reachable(r.vc_serial)) {
            phase_ = DeliveryPhase::Aborted;
            return WcCommand{};
        }
        return WcCommand{};
    }

    case DeliveryPhase::StartPc: {
        const DeliveryRequest &r = active_;
        if (inhibited_[r.destination] || !withinWindow(r, now) ||
            !windowFeasible(r, now, false) || !withinCivilWindow(r, civil_epoch_s, now) ||
            (store_ != nullptr && !bindingMatches(r))) {
            phase_ = vc_opened_ ? DeliveryPhase::Aborting
                               : DeliveryPhase::Aborted;
            if (vc_opened_) {
                noteVcCloseRequested(now);
            }
            return vc_opened_ ? WcCommand{WcCmdKind::VcClose, r.vc_serial, 0}
                              : WcCommand{};
        }
        if (now >= r.deadline) {
            phase_ = vc_opened_ ? DeliveryPhase::Aborting
                               : DeliveryPhase::Aborted;
            if (vc_opened_) {
                noteVcCloseRequested(now);
            }
            return vc_opened_ ? WcCommand{WcCmdKind::VcClose, r.vc_serial, 0}
                              : WcCommand{};
        }
        DeviceRecord *pc = commissioning_.find(r.pc_serial);
        if (pc == nullptr || !supervisor_.reachable(r.pc_serial)) {
            /* PC-only loss before start: order the VC closed (SC73). */
            phase_ = DeliveryPhase::Aborted;
            if (r.vc_serial == 0) {
                return WcCommand{};
            }
            noteVcCloseRequested(now);
            return WcCommand{WcCmdKind::VcClose, r.vc_serial, 0};
        }
        /* The PC start is the irreversible delivery dispatch. */
        if (!recordDispatchIntent(IRR_OP_PHASE_STARTING, now)) {
            phase_ = vc_opened_ ? DeliveryPhase::Aborting
                               : DeliveryPhase::Aborted;
            if (vc_opened_) {
                noteVcCloseRequested(now);
            }
            return vc_opened_ ? WcCommand{WcCmdKind::VcClose, r.vc_serial, 0}
                              : WcCommand{};
        }
        phase_ = DeliveryPhase::Delivering;
        pc_started_ = true;
        WcCommand cmd{WcCmdKind::PcStart, r.pc_serial, 0};
        cmd.operation_id = r.operation_id;
        return cmd;
    }

    case DeliveryPhase::Delivering: {
        const DeliveryRequest &r = active_;
        if (pc_started_) {
            noteMeasuredVolume(fb);
        }
        if (fb.pc_fault) {
            active_pc_fault_ = true;
            active_dose_complete_ = false;
        }
        if (fb.pc_dose_complete && !active_pc_fault_) {
            active_dose_complete_ = true;
            phase_ = DeliveryPhase::StopRequested;
            notePcStopRequested(now);
            return stopPc(r);
        }
        if (fb.pc_terminal) {
            /* A terminal without a completion report is ambiguous: the PC may
             * have faulted early. Record uncertainty, never success. The pump
             * stop itself is confirmed, so isolation need not inhibit the PC. */
            noteStopConfirmed(now);
            (void)observeFlowQuiet(now, fb, false);
            if (r.vc_serial == 0) {
                const auto flow = observeFlowQuiet(now, fb, true);
                if (flow == FlowQuiet::Pending) { phase_ = DeliveryPhase::Isolating; return WcCommand{}; }
                noteMeasuredVolume(fb);
                if (active_measured_observed_) {
                    accounted_ul_[r.destination] += active_measured_ul_;
                }
                /* Confirmed PC terminal is electrical evidence only, never
                 * hydraulic/mechanical isolation of a VC-less line. */
                active_isolation_quality_ = (uint8_t)(flow == FlowQuiet::Proven
                    ? IRR_ISOLATION_HYDRAULIC : IRR_ISOLATION_ELECTRICAL);
                (void)recordTerminal(IRR_OP_OUTCOME_UNCERTAIN, now,
                                     active_isolation_quality_);
                phase_ = DeliveryPhase::Done;
                return WcCommand{};
            }
            phase_ = DeliveryPhase::Isolating;
            noteVcCloseRequested(now);
            return WcCommand{WcCmdKind::VcClose, r.vc_serial, 0};
        }
        if (!supervisor_.reachable(r.pc_serial)) {
            /* PC-only loss mid-delivery: abort, order VC closed (SC73). The
             * terminal record waits for closure (or its bounded timeout). */
            phase_ = DeliveryPhase::Aborted;
            if (r.vc_serial == 0) {
                return WcCommand{};
            }
            noteVcCloseRequested(now);
            return WcCommand{WcCmdKind::VcClose, r.vc_serial, 0};
        }
        if (r.vc_serial != 0 && !supervisor_.reachable(r.vc_serial)) {
            /* Active-VC-only loss: immediate PC stop, no renewed permit (SC74).
             * A VC-less line has no VC to lose, so this check is skipped. */
            phase_ = DeliveryPhase::Aborted;
            notePcStopRequested(now);
            return stopPc(r);
        }
        if (now >= r.deadline) {
            phase_ = DeliveryPhase::Aborted;
            notePcStopRequested(now);
            return stopPc(r);
        }
        return WcCommand{};
    }

    case DeliveryPhase::StopRequested: {
        const DeliveryRequest &r = active_;
        if (pc_started_) {
            noteMeasuredVolume(fb);
        }
        if (fb.pc_fault) {
            active_pc_fault_ = true;
            active_dose_complete_ = false;
        }
        notePcStopRequested(now);
        if (fb.pc_terminal) {
            noteStopConfirmed(now);
            (void)observeFlowQuiet(now, fb, false);
            if (r.vc_serial == 0) {
                const auto flow = observeFlowQuiet(now, fb, true);
                if (flow == FlowQuiet::Pending) { phase_ = DeliveryPhase::Isolating; return WcCommand{}; }
                noteMeasuredVolume(fb);
                if (active_measured_observed_) {
                    accounted_ul_[r.destination] += active_measured_ul_;
                }
                active_isolation_quality_ = (uint8_t)(flow == FlowQuiet::Proven
                    ? IRR_ISOLATION_HYDRAULIC : IRR_ISOLATION_ELECTRICAL);
                (void)recordTerminal(
                    (active_dose_complete_ && !active_pc_fault_)
                        ? IRR_OP_OUTCOME_SUCCESS
                        : IRR_OP_OUTCOME_UNCERTAIN,
                    now, active_isolation_quality_);
                phase_ = DeliveryPhase::Done;
                return WcCommand{};
            }
            phase_ = DeliveryPhase::Isolating;
            noteVcCloseRequested(now);
            return WcCommand{WcCmdKind::VcClose, r.vc_serial, 0};
        }
        if (pcStopWaitExhausted(now)) {
            /* The pump stop could not be confirmed (lost link or no terminal
             * feedback). Isolate anyway, inhibit the shared PC scope, and never
             * report success. */
            if (r.vc_serial == 0) {
                noteMeasuredVolume(fb);
                if (active_measured_observed_) {
                    accounted_ul_[r.destination] += active_measured_ul_;
                }
                active_isolation_quality_ = (uint8_t)IRR_ISOLATION_NONE;
                inhibitUnconfirmedStopScope();
                (void)recordTerminal(IRR_OP_OUTCOME_UNCERTAIN, now,
                                     active_isolation_quality_);
                phase_ = DeliveryPhase::Done;
                return WcCommand{};
            }
            phase_ = DeliveryPhase::Isolating;
            noteVcCloseRequested(now);
            return WcCommand{WcCmdKind::VcClose, r.vc_serial, 0};
        }
        return stopPc(r);
    }

    case DeliveryPhase::Isolating: {
        const DeliveryRequest &r = active_;
        if (pc_started_) {
            noteMeasuredVolume(fb);
        }
        if (fb.pc_fault) {
            active_pc_fault_ = true;
            active_dose_complete_ = false;
        }
        if (active_stop_confirmed_) (void)observeFlowQuiet(now, fb, false);
        if ((r.vc_serial == 0 && active_stop_confirmed_) ||
            (vc_close_requested_us_ != IRR_TIME_NEVER &&
             (fb.vc_closed_ack || flow_electrical_confirmed_us_ != IRR_TIME_NEVER) &&
             supervisor_.reachable(r.vc_serial))) {
            active_isolation_quality_ = (uint8_t)IRR_ISOLATION_ELECTRICAL;
            const auto flow = observeFlowQuiet(now, fb, true);
            if (flow == FlowQuiet::Pending)
                return r.vc_serial == 0 ? stopPc(r) : WcCommand{WcCmdKind::VcClose, r.vc_serial, 0};
            if (active_measured_observed_) {
                accounted_ul_[r.destination] += active_measured_ul_;
            }
            if (flow == FlowQuiet::Proven)
                active_isolation_quality_ = (uint8_t)IRR_ISOLATION_HYDRAULIC;
            if (pc_started_ && !active_stop_confirmed_) {
                /* Valve closure does not prove the pump stopped. Keep the
                 * shared PC scope inhibited until explicit reconciliation. */
                inhibitUnconfirmedStopScope();
            }
            (void)recordTerminal(
                (active_dose_complete_ && active_stop_confirmed_ &&
                 !active_pc_fault_)
                    ? IRR_OP_OUTCOME_SUCCESS
                    : IRR_OP_OUTCOME_UNCERTAIN,
                now, active_isolation_quality_);
            phase_ = DeliveryPhase::Done;
            return WcCommand{};
        }
        if (!supervisor_.reachable(r.vc_serial)) {
            /* Uncertain closure: inhibit the destination (SC70). */
            inhibitDestination(r.destination);
            phase_ = DeliveryPhase::Aborted;
            return WcCommand{};
        }
        noteVcCloseRequested(now);
        if (vcCloseWaitExhausted(now)) {
            /* The VC link is up but closed-position confirmation never arrived:
             * closure is uncertain, so inhibit and never claim isolation. */
            inhibitDestination(r.destination);
            phase_ = DeliveryPhase::Aborted;
            return WcCommand{};
        }
        return WcCommand{WcCmdKind::VcClose, r.vc_serial, 0};
    }

    case DeliveryPhase::Done:
        phase_ = DeliveryPhase::Idle;
        return WcCommand{};

    case DeliveryPhase::Aborting: {
        const DeliveryRequest &r = active_;
        if (pc_started_) {
            noteMeasuredVolume(fb);
        }
        if (fb.pc_fault) {
            active_pc_fault_ = true;
            active_dose_complete_ = false;
        }
        /* Stop the PC first if it was started. The wait is bounded by the stop
         * envelope plus one communication round-trip, and a lost PC link ends
         * it immediately: an unconfirmed pump stop must not prevent VC close. */
        if (pc_started_ && !active_stop_confirmed_) {
            if (fb.pc_terminal) {
                noteStopConfirmed(now);
            } else {
                notePcStopRequested(now);
                if (!pcStopWaitExhausted(now)) {
                    return stopPc(r);
                }
            }
        }
        if (active_stop_confirmed_) (void)observeFlowQuiet(now, fb, false);
        /* Then close the VC if this delivery opened one. A closed feedback that
         * predates the close command is not confirmation. */
        if (r.vc_serial != 0 && vc_opened_) {
            const bool close_issued =
                vc_close_requested_us_ != IRR_TIME_NEVER;
            if (!close_issued || (!fb.vc_closed_ack && active_isolation_quality_ < IRR_ISOLATION_ELECTRICAL) ||
                !supervisor_.reachable(r.vc_serial)) {
                if (!supervisor_.reachable(r.vc_serial)) {
                    /* Uncertain closure: inhibit the destination (SC70). */
                    inhibitDestination(r.destination);
                    phase_ = DeliveryPhase::Aborted;
                    return WcCommand{};
                }
                noteVcCloseRequested(now);
                if (vcCloseWaitExhausted(now)) {
                    /* Close confirmation never arrived while the link stayed up:
                     * closure is uncertain, so inhibit and terminate. */
                    inhibitDestination(r.destination);
                    phase_ = DeliveryPhase::Aborted;
                    return WcCommand{};
                }
                return WcCommand{WcCmdKind::VcClose, r.vc_serial, 0};
            }
            active_isolation_quality_ = (uint8_t)IRR_ISOLATION_ELECTRICAL;
        }
        /* Stop may have timed out rather than been confirmed. Do not allow new
         * work on the shared PC while the pump state is unknown. */
        if (r.vc_serial == 0 && pc_started_ && active_stop_confirmed_)
            active_isolation_quality_ = (uint8_t)IRR_ISOLATION_ELECTRICAL;
        const auto flow = active_isolation_quality_ >= IRR_ISOLATION_ELECTRICAL
            ? observeFlowQuiet(now, fb, true) : FlowQuiet::Unknown;
        if (flow == FlowQuiet::Pending)
            return r.vc_serial == 0 ? stopPc(r) : WcCommand{WcCmdKind::VcClose, r.vc_serial, 0};
        if (flow == FlowQuiet::Proven) active_isolation_quality_ = (uint8_t)IRR_ISOLATION_HYDRAULIC;
        if (pc_started_ && !active_stop_confirmed_) {
            inhibitUnconfirmedStopScope();
        }
        if (active_dispatch_intent_ && active_measured_observed_) {
            accounted_ul_[r.destination] += active_measured_ul_;
        }
        /* Queued work was cancelled on abort; never report success here. */
        (void)recordTerminal(active_dispatch_intent_ ? IRR_OP_OUTCOME_UNCERTAIN
                                                     : IRR_OP_OUTCOME_CANCELLED,
                             now, active_isolation_quality_);
        phase_ = DeliveryPhase::Idle;
        return WcCommand{};
    }

    case DeliveryPhase::Aborted: {
        const DeliveryRequest &r = active_;
        if (pc_started_) {
            noteMeasuredVolume(fb);
        }
        if (fb.pc_fault) {
            active_pc_fault_ = true;
            active_dose_complete_ = false;
        }
        /* Abort is not terminal until the commands it issued have been given a
         * bounded chance to take effect. Jumping straight to Idle after a
         * PC-loss or VC-loss abort could report an outcome before the pump stop
         * or valve close was ever observed. */
        if (pc_started_ && !active_stop_confirmed_) {
            if (fb.pc_terminal) {
                noteStopConfirmed(now);
            } else {
                notePcStopRequested(now);
                if (!pcStopWaitExhausted(now)) {
                    return stopPc(r);
                }
            }
        }
        if (active_stop_confirmed_) (void)observeFlowQuiet(now, fb, false);
        if (r.vc_serial != 0 && vc_opened_) {
            const bool close_issued =
                vc_close_requested_us_ != IRR_TIME_NEVER;
            if (!close_issued || (!fb.vc_closed_ack && active_isolation_quality_ < IRR_ISOLATION_ELECTRICAL) ||
                !supervisor_.reachable(r.vc_serial)) {
                if (!supervisor_.reachable(r.vc_serial)) {
                    inhibitDestination(r.destination);
                } else {
                    noteVcCloseRequested(now);
                    if (!vcCloseWaitExhausted(now)) {
                        return WcCommand{WcCmdKind::VcClose, r.vc_serial, 0};
                    }
                    /* Close confirmation never arrived while the link stayed
                     * up: closure is uncertain, so never claim isolation. */
                    inhibitDestination(r.destination);
                }
            } else {
                active_isolation_quality_ =
                    (uint8_t)IRR_ISOLATION_ELECTRICAL;
            }
        }
        if (r.vc_serial == 0 && pc_started_ && active_stop_confirmed_)
            active_isolation_quality_ = (uint8_t)IRR_ISOLATION_ELECTRICAL;
        const auto flow = active_isolation_quality_ >= IRR_ISOLATION_ELECTRICAL
            ? observeFlowQuiet(now, fb, true) : FlowQuiet::Unknown;
        if (flow == FlowQuiet::Pending)
            return r.vc_serial == 0 ? stopPc(r) : WcCommand{WcCmdKind::VcClose, r.vc_serial, 0};
        if (flow == FlowQuiet::Proven) active_isolation_quality_ = (uint8_t)IRR_ISOLATION_HYDRAULIC;
        if (pc_started_ && !active_stop_confirmed_) {
            inhibitUnconfirmedStopScope();
        }
        if (active_dispatch_intent_ && active_measured_observed_) {
            accounted_ul_[r.destination] += active_measured_ul_;
        }
        (void)recordTerminal(active_dispatch_intent_ ? IRR_OP_OUTCOME_UNCERTAIN
                                                     : IRR_OP_OUTCOME_CANCELLED,
                             now, active_isolation_quality_);
        phase_ = DeliveryPhase::Idle;
        return WcCommand{};
    }
    }

    return WcCommand{};
}

} /* namespace wc */
} /* namespace irr */

/*
 * C bridge for the CCU target skeleton: exercises the coordinator so the linker
 * keeps it in the image and the S12 resource report measures a real footprint.
 */
/**
 * @brief Target self-check: commissioning, supervision, and a first VC-open.
 */
extern "C" int irr_wc_coordinator_selfcheck(void)
{
    using namespace irr::wc;

    CommissioningCoordinator c;
    c.addDevice(1, DeviceRole::Vc, 100);
    c.addDevice(2, DeviceRole::Pc, 200);
    c.bindDestination(1, 0);
    c.arm(1);
    c.arm(2);
    if (!c.validateTopology()) {
        return 1;
    }

    DeviceSupervisor s(c);
    WateringCoordinator w(c, s);
    s.noteLink(1, true, 0);
    s.noteLink(2, true, 0);

    DeliveryRequest r;
    r.destination = 0;
    r.vc_serial = 1;
    r.pc_serial = 2;
    r.volume_ul = 5000;
    r.deadline = 10000000;
    r.pc_permit_us = 3000000;
    if (!w.enqueue(r)) {
        return 1;
    }

    WcCommand cmd = w.step(0, WateringCoordinator::Feedback{});
    return cmd.kind == WcCmdKind::VcOpen ? 0 : 1;
}
