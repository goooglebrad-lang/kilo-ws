#include "controllers/pc/pc_node.h"

bool irr_pc_node_apply(void *ctx, const irr_msg_t *in, irr_msg_t *out,
                       irr_time_us now_us)
{
    irr_pc_node_ctx_t *c = (irr_pc_node_ctx_t *)ctx;

    switch (in->type) {
    case IRR_MSG_HELLO:
        out->type = IRR_MSG_HELLO_ACK;
        out->u.hello_ack.serial = c->serial;
        out->u.hello_ack.role = IRR_DEV_ROLE_PC;
        return true;

    case IRR_MSG_PC_START: {
        irr_pc_order_t order;
        order.valve_index = in->u.pc_start.valve_index;
        order.volume_ul = in->u.pc_start.volume_ul;
        order.deadline = in->u.pc_start.deadline_us;
        order.permit_expiry = in->u.pc_start.permit_us;
        (void)irr_pc_start(c->core, &order, now_us);
        return false;
    }

    case IRR_MSG_PC_STOP:
        irr_pc_stop(c->core, now_us);
        return false;

    case IRR_MSG_PC_RENEW:
        (void)irr_pc_renew(c->core, in->u.pc_renew.permit_us, now_us);
        return false;

    case IRR_MSG_TELEMETRY:
        out->type = IRR_MSG_TELEMETRY;
        out->u.telemetry.device_id = c->serial;
        out->u.telemetry.value = (int32_t)c->level_ml;
        out->u.telemetry.scale = 0;
        out->u.telemetry.timestamp_us = now_us;
        out->u.telemetry.quality =
            c->level_valid ? IRR_QUALITY_VALID : IRR_QUALITY_INVALID;
        return true;

    case IRR_MSG_PC_STATUS:
        out->type = IRR_MSG_PC_STATUS_ACK;
        out->u.pc_status_ack.state = (uint8_t)c->core->state;
        out->u.pc_status_ack.fault = (uint8_t)c->core->fault;
        out->u.pc_status_ack.dose_complete = c->core->dose_complete ? 1u : 0u;
        return true;

    default:
        return false;
    }
}
