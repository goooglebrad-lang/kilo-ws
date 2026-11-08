/**
 * @file pc_node.c
 * @brief Implementation of the PC dispatch binding (see pc_node.h).
 * @req PC-T-005
 * @req PC-T-007
 */

#include "controllers/pc/pc_node.h"

/**
 * @brief Apply one wire message to the PC core and build the response.
 */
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
        order.deadline = irr_time_add_us(now_us,
                              (irr_time_us)in->u.pc_start.timeout_ms * 1000);
        order.permit_expiry = irr_time_add_us(now_us,
                              (irr_time_us)in->u.pc_start.permit_ms * 1000);
        (void)irr_pc_start_op(c->core, &order, in->u.pc_start.operation_id, now_us);
        return false;
    }

    case IRR_MSG_PC_STOP:
        (void)irr_pc_stop_op(c->core, in->u.pc_stop.operation_id, now_us);
        return false;

    case IRR_MSG_PC_RENEW:
        (void)irr_pc_renew_op(
            c->core, in->u.pc_renew.operation_id,
            in->u.pc_renew.renewal_seq,
            (irr_time_us)in->u.pc_renew.permit_ms * 1000, now_us);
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

    case IRR_MSG_PC_STATUS: {
        uint64_t dose_ul = IRR_OPERATION_VOLUME_UNKNOWN;
        irr_validity_t validity = irr_pc_measured_dose(c->core, &dose_ul);
        const bool faulted =
            c->core->state == IRR_PC_STATE_FAULT ||
            c->core->fault != IRR_PC_FAULT_NONE;

        out->type = IRR_MSG_PC_STATUS_ACK;
        /* Bind the report to the operation it describes. A master must reject
         * a report whose ID is absent or does not match its active operation. */
        out->u.pc_status_ack.operation_id = c->core->active_operation_id;
        out->u.pc_status_ack.state = (uint8_t)c->core->state;
        out->u.pc_status_ack.fault = (uint8_t)c->core->fault;
        /* A fault is terminal and can never also be a completed dose. */
        out->u.pc_status_ack.dose_complete =
            (!faulted && c->core->dose_complete) ? 1u : 0u;
        out->u.pc_status_ack.dose_ul = dose_ul;
        out->u.pc_status_ack.dose_validity = (uint8_t)validity;
        return true;
    }

    default:
        return false;
    }
}
