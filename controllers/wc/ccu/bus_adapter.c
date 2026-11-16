#include "controllers/wc/ccu/bus_adapter.h"

#include <string.h>

static void report(void *ctx, const irr_bus_completion_t *completion)
{
    irr_wc_bus_adapter_t *adapter = ctx;
    adapter->result(adapter->ctx, completion);
}

void irr_wc_bus_adapter_init(irr_wc_bus_adapter_t *adapter, irr_master_t *master,
                             const irr_bus_service_config_t *config,
                             irr_wc_bus_result_fn result, void *ctx)
{
    if (adapter == NULL) return;
    memset(adapter, 0, sizeof(*adapter));
    adapter->result = result;
    adapter->ctx = ctx;
    irr_bus_service_init(&adapter->service, master, config);
    if (result != NULL)
        irr_bus_service_set_cancel_notifier(&adapter->service, report, adapter);
}

irr_bus_submit_result_t irr_wc_bus_adapter_submit(irr_wc_bus_adapter_t *adapter,
    irr_link_addr_t dst, const irr_msg_t *msg, uint64_t operation_id, uint32_t tag,
    irr_time_us now_us)
{
    if (adapter == NULL || adapter->result == NULL || msg == NULL ||
        now_us < 0 || now_us >= IRR_TIME_NEVER - IRR_WC_BUS_QUEUE_TIMEOUT_US)
        return IRR_BUS_SUBMIT_INVALID;
    irr_bus_request_t request = {0};
    request.dst = dst;
    request.msg = *msg;
    request.tag = tag;
    request.queued_deadline_us = now_us + IRR_WC_BUS_QUEUE_TIMEOUT_US;
    request.expected_type = IRR_MSG_COMMAND_RESULT;
    request.cls = IRR_BUS_CLASS_CONTROL;
    switch (msg->type) {
    case IRR_MSG_STOP_ALL:
    case IRR_MSG_PC_STOP:
    case IRR_MSG_CLOSE:
        request.cls = IRR_BUS_CLASS_SAFETY;
        break;
    case IRR_MSG_OPEN:
    case IRR_MSG_VC_RENEW:
    case IRR_MSG_PC_START:
    case IRR_MSG_PC_RENEW:
        break;
    case IRR_MSG_STATUS:
    case IRR_MSG_PC_STATUS:
        if (operation_id == 0) return IRR_BUS_SUBMIT_INVALID;
        request.cls = IRR_BUS_CLASS_POLL;
        request.expected_type = msg->type == IRR_MSG_STATUS ?
            IRR_MSG_STATUS_ACK : IRR_MSG_PC_STATUS_ACK;
        request.match_operation = true;
        request.operation_id = operation_id;
        break;
    default:
        return IRR_BUS_SUBMIT_INVALID;
    }
    return irr_bus_service_submit(&adapter->service, &request);
}

irr_bus_event_t irr_wc_bus_adapter_step(irr_wc_bus_adapter_t *adapter,
                                       irr_time_us now_us)
{
    if (adapter == NULL) return IRR_BUS_EVENT_NONE;
    irr_bus_completion_t completion;
    irr_bus_event_t event = irr_bus_service_step(&adapter->service, now_us,
                                                &completion);
    if (event != IRR_BUS_EVENT_NONE && adapter->result != NULL)
        report(adapter, &completion);
    return event;
}
