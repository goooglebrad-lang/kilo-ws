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

#ifdef __cplusplus

#include "controllers/wc/ccu/check_coordinator.h"
#include "controllers/wc/ccu/watering_loop.h"
#include "controllers/wc/ccu/wc_coordinator.h"
#include "shared/control/quality.h"

namespace irr {
namespace wc {

class CcuRuntime {
public:
    CcuRuntime();

    /* Boot-integrity checks: record per-subsystem evidence, then finalize. */
    void recordBootCheck(uint32_t id, bool pass, irr_time_us now_us);
    bool bootReady(irr_time_us now_us);

    /* Advance the watering loop; returns the bus command to apply. */
    WcCommand step(irr_time_us now_us, int64_t epoch_s,
                   const WateringCoordinator::Feedback &fb,
                   const irr_telemetry_t *moisture, int32_t day_index);

    CommissioningCoordinator &commissioning() { return cc_; }
    DeviceSupervisor &supervisor() { return sup_; }
    WateringCoordinator &watering() { return wc_; }
    WateringLoop &loop() { return loop_; }
    BootIntegrityCoordinator &boot() { return boot_; }

private:
    CommissioningCoordinator cc_;
    DeviceSupervisor sup_;
    WateringCoordinator wc_;
    WateringLoop loop_;
    BootIntegrityCoordinator boot_;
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

void *irr_ccu_runtime_instance(void);
void irr_ccu_runtime_record_boot(uint32_t id, bool pass, uint64_t now_us);
bool irr_ccu_runtime_boot_ready(uint64_t now_us);

/* Commissioning bridge: build the device inventory from bus discovery. `role`
 * is 0 = VC, 1 = PC. Returns 1 on success. */
int irr_ccu_runtime_add_device(uint32_t serial, int role, uint32_t address);
int irr_ccu_runtime_bind_destination(uint32_t serial, int destination);
int irr_ccu_runtime_arm(uint32_t serial);
int irr_ccu_runtime_note_link(uint32_t serial, int up, uint64_t now_us);

/* Look up a commissioned device's bus address (0 when unknown). */
uint32_t irr_ccu_runtime_address(uint32_t serial);

/* PC delivery order carried with IRR_CCU_WC_PCSTART / IRR_CCU_WC_PCRENEW. */
typedef struct {
    uint8_t valve_index; /* 0..3 outlet */
    uint64_t volume_ul;
    int64_t deadline_us; /* absolute completion deadline */
    int64_t permit_us;   /* absolute permit expiry */
} irr_ccu_order_t;

/* Advance one tick; returns IRR_CCU_WC_* and fills *serial / *lease_us (and
 * *order for PC commands; may be NULL). */
int irr_ccu_runtime_tick(uint64_t now_us, int64_t epoch_s,
                         bool vc_open_ack, bool vc_closed_ack,
                         bool pc_terminal, bool pc_dose_complete,
                         uint64_t pc_dose_ul,
                         uint32_t *serial, uint64_t *lease_us,
                         irr_ccu_order_t *order);

#ifdef __cplusplus
}
#endif

#endif /* IRR_CONTROLLERS_WC_CCU_CCU_RUNTIME_H */
