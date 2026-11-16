/**
 * @file vc_node.c
 * @brief Implementation of the VC dispatch binding (see vc_node.h).
 * @req VC-T-004
 */

#include "controllers/vc/vc_node.h"

irr_vc_result_t irr_vc_node_command_result(irr_vc_node_ctx_t *ctx,
    const irr_msg_t *in, irr_time_us now_us)
{
    switch (in->type) {
    case IRR_MSG_OPEN:
        return irr_vc_open_op(ctx->core, ctx->core->address,
            in->u.vc_open.operation_id, in->u.vc_open.lease_us,
            in->u.vc_open.max_total_us, now_us);
    case IRR_MSG_CLOSE:
        return irr_vc_close_op(ctx->core, ctx->core->address,
            in->u.vc_close.operation_id, now_us);
    case IRR_MSG_VC_RENEW:
        return irr_vc_renew_op(ctx->core, ctx->core->address,
            in->u.vc_renew.operation_id, in->u.vc_renew.renewal_seq,
            (uint64_t)in->u.vc_renew.permit_ms * 1000u, now_us);
    case IRR_MSG_STOP_ALL:
        return irr_vc_command(ctx->core, ctx->core->address,
            IRR_VC_CMD_STOP, 0, now_us) ?
            IRR_VC_RESULT_APPLIED : IRR_VC_RESULT_FAULT;
    default:
        irr_vc_expire(ctx->core, now_us);
        return IRR_VC_RESULT_INVALID;
    }
}

/**
 * @brief Apply one wire message to the VC core and build the response.
 */
bool irr_vc_node_apply(void *ctx, const irr_msg_t *in, irr_msg_t *out,
                       irr_time_us now_us)
{
    irr_vc_node_ctx_t *c = (irr_vc_node_ctx_t *)ctx;
    irr_vc_expire(c->core, now_us);

    switch (in->type) {
    case IRR_MSG_HELLO:
        out->type = IRR_MSG_HELLO_ACK;
        out->u.hello_ack.serial = c->serial;
        out->u.hello_ack.role = IRR_DEV_ROLE_VC;
        return true;

    case IRR_MSG_OPEN:
    case IRR_MSG_CLOSE:
    case IRR_MSG_VC_RENEW:
    case IRR_MSG_STOP_ALL: {
        uint64_t operation_id = in->type == IRR_MSG_OPEN ?
            in->u.vc_open.operation_id : in->type == IRR_MSG_CLOSE ?
            in->u.vc_close.operation_id : in->type == IRR_MSG_VC_RENEW ?
            in->u.vc_renew.operation_id : c->core->operation_id;
        out->type = IRR_MSG_COMMAND_RESULT;
        out->u.command_result.command = (uint8_t)in->type;
        out->u.command_result.operation_id = operation_id;
        out->u.command_result.result =
            (uint8_t)irr_vc_node_command_result(c, in, now_us);
        return true;
    }

    case IRR_MSG_STATUS:
        out->type = IRR_MSG_STATUS_ACK;
        out->u.status_ack.operation_id = c->core->operation_id;
        out->u.status_ack.electrical_state = (uint8_t)c->core->state;
        out->u.status_ack.fault = (uint8_t)c->core->fault;
        out->u.status_ack.lease_active = c->core->lease_expiry_us > now_us;
        out->u.status_ack.open =
            (c->core->state == IRR_VC_STATE_OPENING ||
             c->core->state == IRR_VC_STATE_OPEN);
        /* The node context retains no position sample or feedback validity. */
        out->u.status_ack.position_validity = IRR_VALIDITY_UNKNOWN;
        return true;

    case IRR_MSG_TELEMETRY:
        out->type = IRR_MSG_TELEMETRY;
        out->u.telemetry.device_id = c->serial;
        out->u.telemetry.value = (int32_t)(c->moisture_pct * 10); /* permille */
        out->u.telemetry.scale = 0;
        out->u.telemetry.timestamp_us = now_us;
        out->u.telemetry.quality =
            c->moisture_valid ? IRR_QUALITY_VALID : IRR_QUALITY_INVALID;
        return true;

    default:
        return false;
    }
}
