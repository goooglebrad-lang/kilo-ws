#include "controllers/wc/ccu/ccu_runtime.h"

namespace irr {
namespace wc {

CcuRuntime::CcuRuntime()
    : sup_(cc_), wc_(cc_, sup_), loop_(cc_, sup_, wc_)
{
    /* Dependency-ordered boot checks (S14): identity/storage, config, bus. */
    boot_.addCheck(1, -1, true, 0);  /* identity + durable storage */
    boot_.addCheck(2, 1, true, 0);   /* validated config */
    boot_.addCheck(3, -1, true, 0);  /* RS-485 bus present */
    boot_.start();
}

void CcuRuntime::recordBootCheck(uint32_t id, bool pass, irr_time_us now_us)
{
    boot_.recordResult(id, pass, now_us);
}

bool CcuRuntime::bootReady(irr_time_us now_us)
{
    return boot_.finalize(now_us);
}

WcCommand CcuRuntime::step(irr_time_us now_us, int64_t epoch_s,
                           const WateringCoordinator::Feedback &fb,
                           const irr_telemetry_t *moisture, int32_t day_index)
{
    (void)boot_.finalize(now_us);
    return loop_.step(now_us, epoch_s, fb, moisture, day_index);
}

} // namespace wc
} // namespace irr

/* ---- C bridge: single static instance, no heap ---- */

static irr::wc::CcuRuntime g_ccu_runtime;

extern "C" {

void *irr_ccu_runtime_instance(void)
{
    return &g_ccu_runtime;
}

void irr_ccu_runtime_record_boot(uint32_t id, bool pass, uint64_t now_us)
{
    g_ccu_runtime.recordBootCheck(id, pass, (irr_time_us)now_us);
}

bool irr_ccu_runtime_boot_ready(uint64_t now_us)
{
    return g_ccu_runtime.bootReady((irr_time_us)now_us);
}

int irr_ccu_runtime_add_device(uint32_t serial, int role, uint32_t address)
{
    irr::wc::DeviceRole r = (role == 1) ? irr::wc::DeviceRole::Pc
                                        : irr::wc::DeviceRole::Vc;
    return g_ccu_runtime.commissioning().addDevice(serial, r, address) ? 1 : 0;
}

int irr_ccu_runtime_bind_destination(uint32_t serial, int destination)
{
    return g_ccu_runtime.commissioning().bindDestination(serial, destination)
               ? 1
               : 0;
}

int irr_ccu_runtime_arm(uint32_t serial)
{
    return g_ccu_runtime.commissioning().arm(serial) ? 1 : 0;
}

int irr_ccu_runtime_note_link(uint32_t serial, int up, uint64_t now_us)
{
    g_ccu_runtime.supervisor().noteLink(serial, up != 0, (irr_time_us)now_us);
    return 1;
}

uint32_t irr_ccu_runtime_address(uint32_t serial)
{
    irr::wc::DeviceRecord *d = g_ccu_runtime.commissioning().find(serial);
    return (d != nullptr) ? d->address : 0u;
}

int irr_ccu_runtime_tick(uint64_t now_us, int64_t epoch_s,
                         bool vc_open_ack, bool vc_closed_ack,
                         bool pc_terminal, bool pc_dose_complete,
                         uint64_t pc_dose_ul,
                         uint32_t *serial, uint64_t *lease_us,
                         irr_ccu_order_t *order)
{
    irr::wc::WateringCoordinator::Feedback fb;
    fb.vc_open_ack = vc_open_ack;
    fb.vc_closed_ack = vc_closed_ack;
    fb.pc_terminal = pc_terminal;
    fb.pc_dose_complete = pc_dose_complete;
    fb.pc_dose_ul = pc_dose_ul;

    irr::wc::WcCommand cmd =
        g_ccu_runtime.step((irr_time_us)now_us, epoch_s, fb, nullptr, 0);

    if (serial != NULL) {
        *serial = cmd.serial;
    }
    if (lease_us != NULL) {
        *lease_us = (uint64_t)cmd.lease_us;
    }
    if (order != NULL) {
        const irr::wc::DeliveryRequest &r = g_ccu_runtime.watering().current();
        order->valve_index = (uint8_t)(r.destination > 0 ? r.destination - 1 : 0);
        order->volume_ul = r.volume_ul;
        order->deadline_us = (int64_t)r.deadline;
        order->permit_us = (int64_t)((irr_time_us)now_us + r.pc_permit_us);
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
