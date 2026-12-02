/**
 * @file pc_node.c
 * @brief Implementation of the PC dispatch binding (see pc_node.h).
 * @req PC-T-005
 * @req PC-T-007
 */

#include "controllers/pc/pc_node.h"

#include <string.h>

void irr_pc_node_init(irr_pc_node_ctx_t *ctx, irr_pc_t *core, uint32_t serial)
{
    memset(ctx, 0, sizeof(*ctx));
    ctx->core = core;
    ctx->serial = serial;
}

/**
 * @brief Apply one wire message to the PC core and build the response.
 */
bool irr_pc_node_apply(void *ctx, const irr_msg_t *in, irr_msg_t *out,
                       irr_time_us now_us)
{
    return irr_pc_node_apply_from(ctx, in, out, now_us, 0, 0);
}

bool irr_pc_node_apply_from(void *ctx, const irr_msg_t *in, irr_msg_t *out,
                            irr_time_us now_us, uint8_t source, uint16_t session)
{
    irr_pc_node_ctx_t *c = (irr_pc_node_ctx_t *)ctx;
    uint64_t operation_id = 0;
    bool applied = false;
    bool invalid = false;
    bool identified = true;
    irr_pc_node_replay_t intent = {0};
    intent.source = source;
    intent.session = session;
    intent.command = (uint8_t)in->type;
    switch (in->type) {
    case IRR_MSG_PC_START:
        intent.operation_id = in->u.pc_start.operation_id;
        intent.volume_ul = in->u.pc_start.volume_ul;
        intent.timeout_ms = in->u.pc_start.timeout_ms;
        intent.permit_ms = in->u.pc_start.permit_ms;
        intent.valve_index = in->u.pc_start.valve_index;
        break;
    case IRR_MSG_PC_STOP:
        intent.operation_id = in->u.pc_stop.operation_id;
        break;
    case IRR_MSG_PC_RENEW:
        intent.operation_id = in->u.pc_renew.operation_id;
        intent.renewal_seq = in->u.pc_renew.renewal_seq;
        intent.permit_ms = in->u.pc_renew.permit_ms;
        break;
    default:
        identified = false;
        break;
    }
    if (identified) {
        for (uint8_t i = 0; i < c->replay_count; ++i) {
            const irr_pc_node_replay_t *entry = &c->replay[i];
            if (entry->source != source || entry->session != session ||
                entry->command != intent.command ||
                entry->operation_id != intent.operation_id ||
                entry->renewal_seq != intent.renewal_seq) continue;
            /* Compare wire fields, not padded structs or receipt-derived times.
             * A hit must not consult or mutate current operation state. */
            const bool exact = entry->volume_ul == intent.volume_ul &&
                entry->timeout_ms == intent.timeout_ms &&
                entry->permit_ms == intent.permit_ms &&
                entry->valve_index == intent.valve_index;
            out->type = IRR_MSG_COMMAND_RESULT;
            out->u.command_result.command = intent.command;
            out->u.command_result.operation_id = intent.operation_id;
            out->u.command_result.result = exact ? IRR_COMMAND_RESULT_DUPLICATE :
                IRR_COMMAND_RESULT_CONFLICT;
            return true;
        }
    }

    switch (in->type) {
    case IRR_MSG_HELLO:
        out->type = IRR_MSG_HELLO_ACK;
        out->u.hello_ack.serial = c->serial;
        out->u.hello_ack.role = IRR_DEV_ROLE_PC;
        return true;

    case IRR_MSG_PC_START: {
        operation_id = in->u.pc_start.operation_id;
        irr_pc_order_t order;
        order.valve_index = in->u.pc_start.valve_index;
        order.volume_ul = in->u.pc_start.volume_ul;
        order.deadline = irr_time_add_us(now_us,
                              (irr_time_us)in->u.pc_start.timeout_ms * 1000);
        order.permit_expiry = irr_time_add_us(now_us,
                              (irr_time_us)in->u.pc_start.permit_ms * 1000);
        invalid = operation_id == 0 || now_us < 0 ||
            order.volume_ul == 0 ||
            order.volume_ul == IRR_OPERATION_VOLUME_UNKNOWN ||
            order.valve_index > IRR_PC_VALVE_INDEX_MAX ||
            c->core->cfg.ul_per_pulse == 0 ||
            order.volume_ul / c->core->cfg.ul_per_pulse <
                c->core->cfg.dose_guard_min_pulses ||
            order.deadline == IRR_TIME_NEVER || order.permit_expiry == IRR_TIME_NEVER ||
            order.deadline <= now_us || order.permit_expiry <= now_us;
        if (!invalid) {
            if (c->core->order_active && c->core->active_operation_id == operation_id) {
                /* A relative wire retry denotes its original receipt, not a
                 * later deadline or the currently renewed permit. */
                order.deadline = irr_time_add_us(c->core->start_received_us,
                    (irr_time_us)in->u.pc_start.timeout_ms * 1000);
                order.permit_expiry = irr_time_add_us(c->core->start_received_us,
                    (irr_time_us)in->u.pc_start.permit_ms * 1000);
            }
            applied = irr_pc_start_op(c->core, &order, operation_id, now_us);
        }
        break;
    }

    case IRR_MSG_PC_STOP:
        operation_id = in->u.pc_stop.operation_id;
        invalid = operation_id == 0;
        if (!invalid) {
            applied = irr_pc_stop_op(c->core, operation_id, now_us);
        }
        break;

    case IRR_MSG_PC_RENEW:
        operation_id = in->u.pc_renew.operation_id;
        invalid = operation_id == 0 || in->u.pc_renew.permit_ms == 0 ||
            in->u.pc_renew.renewal_seq == 0;
        if (!invalid) {
            applied = irr_pc_renew_op(
                c->core, operation_id, in->u.pc_renew.renewal_seq,
                (irr_time_us)in->u.pc_renew.permit_ms * 1000, now_us);
        }
        break;

    case IRR_MSG_STOP_ALL:
        operation_id = c->core->active_operation_id;
        irr_pc_stop(c->core, now_us);
        applied = true; /* Protective request accepted, not verified no-flow. */
        break;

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
            (!faulted && validity == IRR_VALIDITY_VALID &&
             c->core->dose_complete) ? 1u : 0u;
        out->u.pc_status_ack.dose_ul = dose_ul;
        out->u.pc_status_ack.dose_validity = (uint8_t)validity;
        return true;
    }

    default:
        return false;
    }

    out->type = IRR_MSG_COMMAND_RESULT;
    out->u.command_result.command = (uint8_t)in->type;
    out->u.command_result.operation_id = operation_id;
    if (identified && applied) {
        c->replay[c->replay_next] = intent;
        c->replay_next = (uint8_t)((c->replay_next + 1u) % IRR_PC_NODE_REPLAY_CAPACITY);
        if (c->replay_count < IRR_PC_NODE_REPLAY_CAPACITY) c->replay_count++;
    }
    out->u.command_result.result = applied ? IRR_COMMAND_RESULT_APPLIED :
        invalid ? IRR_COMMAND_RESULT_INVALID :
        (c->core->state == IRR_PC_STATE_FAULT ||
         c->core->fault != IRR_PC_FAULT_NONE) ? IRR_COMMAND_RESULT_FAULT :
        IRR_COMMAND_RESULT_CONFLICT;
    return true;
}
