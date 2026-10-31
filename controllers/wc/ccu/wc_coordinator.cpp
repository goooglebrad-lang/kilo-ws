#include "controllers/wc/ccu/wc_coordinator.h"

namespace irr {
namespace wc {

/* ------------------------------------------------------------------------- */
/* CommissioningCoordinator                                                    */
/* ------------------------------------------------------------------------- */

bool CommissioningCoordinator::addDevice(uint32_t serial, DeviceRole role,
                                         uint32_t address)
{
    if (count_ >= kMaxDevices) {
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

bool CommissioningCoordinator::bindDestination(uint32_t serial, int destination)
{
    DeviceRecord *d = find(serial);
    if (d == nullptr || destination < 0 || destination >= kMaxDestinations) {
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

bool CommissioningCoordinator::replaceDevice(uint32_t old_serial,
                                             uint32_t new_serial,
                                             uint32_t new_address)
{
    DeviceRecord *old = find(old_serial);
    if (old == nullptr || find(new_serial) != nullptr) {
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
    return true;
}

bool CommissioningCoordinator::setRevision(uint32_t serial, uint32_t revision)
{
    DeviceRecord *d = find(serial);
    if (d == nullptr) {
        return false;
    }
    d->revision = revision;
    return true;
}

bool CommissioningCoordinator::arm(uint32_t serial)
{
    DeviceRecord *d = find(serial);
    if (d == nullptr) {
        return false;
    }
    d->armed = true;
    return true;
}

bool CommissioningCoordinator::disarm(uint32_t serial)
{
    DeviceRecord *d = find(serial);
    if (d == nullptr) {
        return false;
    }
    d->armed = false;
    return true;
}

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

DeviceRecord *CommissioningCoordinator::find(uint32_t serial)
{
    for (size_t i = 0; i < count_; i++) {
        if (devices_[i].serial == serial) {
            return &devices_[i];
        }
    }
    return nullptr;
}

const DeviceRecord *CommissioningCoordinator::find(uint32_t serial) const
{
    for (size_t i = 0; i < count_; i++) {
        if (devices_[i].serial == serial) {
            return &devices_[i];
        }
    }
    return nullptr;
}

DeviceRecord *CommissioningCoordinator::findByDestination(int destination)
{
    for (size_t i = 0; i < count_; i++) {
        if (devices_[i].destination == destination) {
            return &devices_[i];
        }
    }
    return nullptr;
}

const DeviceRecord *CommissioningCoordinator::findByDestination(int destination) const
{
    for (size_t i = 0; i < count_; i++) {
        if (devices_[i].destination == destination) {
            return &devices_[i];
        }
    }
    return nullptr;
}

DeviceRecord *CommissioningCoordinator::at(size_t i)
{
    return (i < count_) ? &devices_[i] : nullptr;
}

/* ------------------------------------------------------------------------- */
/* DeviceSupervisor                                                           */
/* ------------------------------------------------------------------------- */

void DeviceSupervisor::noteLink(uint32_t serial, bool up, irr_time_us now)
{
    DeviceRecord *d = commissioning_.find(serial);
    if (d == nullptr) {
        return;
    }
    d->link_up = up;
    d->last_heard_us = now;
    if (!up) {
        d->awaiting_ack = false;
    }
}

void DeviceSupervisor::markAckPending(uint32_t serial, bool pending, irr_time_us now)
{
    DeviceRecord *d = commissioning_.find(serial);
    if (d == nullptr) {
        return;
    }
    d->awaiting_ack = pending;
    if (pending) {
        d->last_heard_us = now;
    }
}

void DeviceSupervisor::setLease(uint32_t serial, irr_time_us expiry_us)
{
    DeviceRecord *d = commissioning_.find(serial);
    if (d == nullptr) {
        return;
    }
    d->lease_expiry_us = expiry_us;
}

bool DeviceSupervisor::reachable(uint32_t serial) const
{
    const DeviceRecord *d = commissioning_.find(serial);
    return d != nullptr && d->link_up;
}

bool DeviceSupervisor::leaseHolds(uint32_t serial, irr_time_us now) const
{
    const DeviceRecord *d = commissioning_.find(serial);
    return d != nullptr && d->lease_expiry_us > now;
}

bool DeviceSupervisor::hasPendingAck(uint32_t serial) const
{
    const DeviceRecord *d = commissioning_.find(serial);
    return d != nullptr && d->awaiting_ack;
}

bool DeviceSupervisor::permitAllowed(uint32_t vc_serial, irr_time_us pc_permit_us,
                                     irr_time_us margin_us, irr_time_us now) const
{
    const DeviceRecord *d = commissioning_.find(vc_serial);
    if (d == nullptr) {
        return false;
    }
    /* Confirmed remaining VC lease must exceed the PC permit + margins. */
    return d->lease_expiry_us > now &&
           (d->lease_expiry_us - now) >= (pc_permit_us + margin_us);
}

void DeviceSupervisor::reconcileReconnect(uint32_t serial, irr_time_us now)
{
    DeviceRecord *d = commissioning_.find(serial);
    if (d == nullptr) {
        return;
    }
    d->link_up = true;
    d->last_heard_us = now;
    d->awaiting_ack = false; /* clears link uncertainty only */
}

/* ------------------------------------------------------------------------- */
/* WateringCoordinator                                                        */
/* ------------------------------------------------------------------------- */

WateringCoordinator::WateringCoordinator(CommissioningCoordinator &commissioning,
                                         DeviceSupervisor &supervisor)
    : commissioning_(commissioning), supervisor_(supervisor)
{
}

bool WateringCoordinator::enqueue(const DeliveryRequest &request)
{
    if (request.destination < 0 || request.destination >= kMaxDestinations) {
        return false;
    }
    if (inhibited_[request.destination]) {
        return false; /* inhibited destination (uncertain isolation) */
    }
    if (queue_count_ >= kMaxQueue) {
        return false;
    }
    size_t tail = (queue_head_ + queue_count_) % kMaxQueue;
    queue_[tail] = request;
    queue_count_++;
    return true;
}

void WateringCoordinator::abort(irr_time_us now)
{
    (void)now;
    phase_ = DeliveryPhase::Aborted;
}

void WateringCoordinator::reconcileReconnect(uint32_t serial, irr_time_us now)
{
    supervisor_.reconcileReconnect(serial, now);
}

void WateringCoordinator::inhibitDestination(int destination)
{
    if (destination >= 0 && destination < kMaxDestinations) {
        inhibited_[destination] = true;
    }
}

bool WateringCoordinator::isInhibited(int destination) const
{
    return destination >= 0 && destination < kMaxDestinations &&
           inhibited_[destination];
}

uint64_t WateringCoordinator::volumeAccounted(int destination) const
{
    if (destination < 0 || destination >= kMaxDestinations) {
        return 0;
    }
    return accounted_ul_[destination];
}

irr_time_us WateringCoordinator::leaseFor(const DeliveryRequest &r)
{
    return r.pc_permit_us + kStopMarginUs + kDriftMarginUs + kCommMarginUs;
}

WcCommand WateringCoordinator::openVc(const DeliveryRequest &r, irr_time_us now)
{
    irr_time_us lease = leaseFor(r);
    supervisor_.setLease(r.vc_serial, now + lease);
    return WcCommand{WcCmdKind::VcOpen, r.vc_serial, lease};
}

WcCommand WateringCoordinator::step(irr_time_us now, const Feedback &fb)
{
    if (phase_ == DeliveryPhase::Idle && queue_count_ > 0) {
        active_ = queue_[queue_head_];
        queue_head_ = (queue_head_ + 1) % kMaxQueue;
        queue_count_--;
        phase_ = DeliveryPhase::PrepareVc;
    }

    switch (phase_) {
    case DeliveryPhase::Idle:
        return WcCommand{};

    case DeliveryPhase::PrepareVc: {
        const DeliveryRequest &r = active_;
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
        WcCommand cmd = openVc(r, now);
        phase_ = DeliveryPhase::AwaitVcAck;
        return cmd;
    }

    case DeliveryPhase::AwaitVcAck: {
        const DeliveryRequest &r = active_;
        if (fb.vc_open_ack) {
            irr_time_us margin = kStopMarginUs + kDriftMarginUs;
            if (!supervisor_.permitAllowed(r.vc_serial, r.pc_permit_us, margin,
                                           now)) {
                /* Lease too short: renew before granting the PC permit. */
                irr_time_us lease = leaseFor(r);
                supervisor_.setLease(r.vc_serial, now + lease);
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
        DeviceRecord *pc = commissioning_.find(r.pc_serial);
        if (pc == nullptr || !supervisor_.reachable(r.pc_serial)) {
            /* PC-only loss before start: order the VC closed (SC73). */
            phase_ = DeliveryPhase::Aborted;
            return WcCommand{WcCmdKind::VcClose, r.vc_serial, 0};
        }
        phase_ = DeliveryPhase::Delivering;
        return WcCommand{WcCmdKind::PcStart, r.pc_serial, 0};
    }

    case DeliveryPhase::Delivering: {
        const DeliveryRequest &r = active_;
        if (fb.pc_dose_complete) {
            phase_ = DeliveryPhase::StopRequested;
            return WcCommand{WcCmdKind::PcStop, r.pc_serial, 0};
        }
        if (fb.pc_terminal) {
            /* VC-less line: account on terminal stop (no VC to isolate). */
            if (r.vc_serial == 0) {
                accounted_ul_[r.destination] += r.volume_ul;
                phase_ = DeliveryPhase::Done;
                return WcCommand{};
            }
            phase_ = DeliveryPhase::Isolating;
            return WcCommand{WcCmdKind::VcClose, r.vc_serial, 0};
        }
        if (!supervisor_.reachable(r.pc_serial)) {
            /* PC-only loss mid-delivery: abort, order VC closed (SC73). */
            phase_ = DeliveryPhase::Aborted;
            return WcCommand{r.vc_serial == 0 ? WcCmdKind::None : WcCmdKind::VcClose,
                             r.vc_serial, 0};
        }
        if (!supervisor_.reachable(r.vc_serial)) {
            /* Active-VC-only loss: immediate PC stop, no renewed permit (SC74). */
            phase_ = DeliveryPhase::Aborted;
            return WcCommand{WcCmdKind::PcStop, r.pc_serial, 0};
        }
        if (now >= r.deadline) {
            phase_ = DeliveryPhase::Aborted;
            return WcCommand{WcCmdKind::PcStop, r.pc_serial, 0};
        }
        return WcCommand{};
    }

    case DeliveryPhase::StopRequested: {
        const DeliveryRequest &r = active_;
        if (fb.pc_terminal) {
            /* VC-less line: account on clean stop (no VC to isolate). */
            if (r.vc_serial == 0) {
                accounted_ul_[r.destination] += r.volume_ul;
                phase_ = DeliveryPhase::Done;
                return WcCommand{};
            }
            phase_ = DeliveryPhase::Isolating;
            return WcCommand{WcCmdKind::VcClose, r.vc_serial, 0};
        }
        return WcCommand{WcCmdKind::PcStop, r.pc_serial, 0};
    }

    case DeliveryPhase::Isolating: {
        const DeliveryRequest &r = active_;
        if (fb.vc_closed_ack) {
            accounted_ul_[r.destination] += r.volume_ul;
            phase_ = DeliveryPhase::Done;
            return WcCommand{};
        }
        if (!supervisor_.reachable(r.vc_serial)) {
            /* Uncertain closure: inhibit the destination (SC70). */
            inhibitDestination(r.destination);
            phase_ = DeliveryPhase::Aborted;
            return WcCommand{};
        }
        return WcCommand{WcCmdKind::VcClose, r.vc_serial, 0};
    }

    case DeliveryPhase::Done:
        phase_ = DeliveryPhase::Idle;
        return WcCommand{};

    case DeliveryPhase::Aborted:
        phase_ = DeliveryPhase::Idle;
        return WcCommand{};
    }

    return WcCommand{};
}

} /* namespace wc */
} /* namespace irr */

/*
 * C bridge for the CCU target skeleton: exercises the coordinator so the linker
 * keeps it in the image and the S12 resource report measures a real footprint.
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
