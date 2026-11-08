/**
 * @file vc_node.c
 * @brief Implementation of the VC dispatch binding (see vc_node.h).
 * @req VC-T-004
 */

#include "controllers/vc/vc_node.h"

/**
 * @brief Apply one wire message to the VC core and build the response.
 */
bool irr_vc_node_apply(void *ctx, const irr_msg_t *in, irr_msg_t *out,
                       irr_time_us now_us)
{
    irr_vc_node_ctx_t *c = (irr_vc_node_ctx_t *)ctx;

    switch (in->type) {
    case IRR_MSG_HELLO:
        out->type = IRR_MSG_HELLO_ACK;
        out->u.hello_ack.serial = c->serial;
        out->u.hello_ack.role = IRR_DEV_ROLE_VC;
        return true;

    case IRR_MSG_OPEN:
        (void)irr_vc_command(c->core, c->core->address, IRR_VC_CMD_OPEN,
                             c->lease_us, now_us);
        return false;

    case IRR_MSG_CLOSE:
        (void)irr_vc_command(c->core, c->core->address, IRR_VC_CMD_CLOSE, 0,
                             now_us);
        return false;

    case IRR_MSG_STATUS:
        out->type = IRR_MSG_STATUS_ACK;
        out->u.status_ack.open =
            (c->core->state == IRR_VC_STATE_OPENING ||
             c->core->state == IRR_VC_STATE_OPEN);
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
