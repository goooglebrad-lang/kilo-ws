#ifndef IRR_WC_CCU_BUS_ADAPTER_H
#define IRR_WC_CCU_BUS_ADAPTER_H

#include "shared/comm/bus_service.h"

#ifdef __cplusplus
extern "C" {
#endif

/* One bus-task owner. Completion means a correlated reply, not physical proof.
 * TIMEOUT/SEND_UNCERTAIN and transmitted cancellation are uncertain outcomes.
 * The callback is synchronous; it must not reenter the adapter. */
typedef void (*irr_wc_bus_result_fn)(void *ctx,
                                     const irr_bus_completion_t *completion);
typedef struct {
    irr_bus_service_t service;
    irr_wc_bus_result_fn result;
    void *ctx;
} irr_wc_bus_adapter_t;

#define IRR_WC_BUS_QUEUE_TIMEOUT_US 5000000

void irr_wc_bus_adapter_init(irr_wc_bus_adapter_t *adapter, irr_master_t *master,
                             const irr_bus_service_config_t *config,
                             irr_wc_bus_result_fn result, void *ctx);
/* STATUS/PC_STATUS require a nonzero expected operation; mutations derive their
 * operation from the payload. Protective stops always use SAFETY priority. */
irr_bus_submit_result_t irr_wc_bus_adapter_submit(irr_wc_bus_adapter_t *adapter,
    irr_link_addr_t dst, const irr_msg_t *msg, uint64_t operation_id, uint32_t tag,
    irr_time_us now_us);
irr_bus_event_t irr_wc_bus_adapter_step(irr_wc_bus_adapter_t *adapter,
                                       irr_time_us now_us);

#ifdef __cplusplus
}
#endif
#endif
