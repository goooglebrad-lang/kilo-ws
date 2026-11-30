/**
 * @file bus_service.c
 * @brief Implementation of the portable master-side bus service (see
 *        bus_service.h).
 *
 * @req COM-T-009
 */

#include "shared/comm/bus_service.h"

#include <string.h>

/** @brief Maximum cancellations reported by one preemption/fault. */
#define IRR_BUS_CANCEL_BATCH (IRR_BUS_SERVICE_QUEUE_DEPTH + 1u)

static bool bus_request_expects_response(const irr_bus_request_t *request);

/**
 * @brief Return the later of two monotonic instants.
 * @param a  First instant.
 * @param b  Second instant.
 * @return   Later instant.
 */
static irr_time_us bus_later(irr_time_us a, irr_time_us b)
{
    return irr_time_compare(a, b) >= 0 ? a : b;
}

/**
 * @brief Enter the TX-settle wait with a deadline.
 * @param service     Service state.
 * @param deadline_us Settle deadline.
 */
static void bus_begin_settle(irr_bus_service_t *service, irr_time_us deadline_us)
{
    service->tx_settle_pending = true;
    service->tx_settle_deadline_us = deadline_us;
}

/**
 * @brief Test whether a monotonic instant is usable.
 * @param t  Instant.
 * @return   true when non-negative and finite.
 */
static bool bus_time_valid(irr_time_us t)
{
    return t >= 0 && t < IRR_TIME_NEVER;
}

/**
 * @brief Increment a counter with saturation.
 * @param counter  Counter to increment.
 */
static void bus_count(uint32_t *counter)
{
    if (*counter != UINT32_MAX) {
        (*counter)++;
    }
}

/**
 * @brief Clamp a strictly positive duration to the service maximum.
 * @param value     Candidate duration.
 * @param fallback  Value used when @p value is not positive.
 * @return          Clamped duration.
 */
static irr_time_us bus_clamp_positive(irr_time_us value, irr_time_us fallback)
{
    if (value <= 0) {
        return fallback;
    }
    return value > IRR_BUS_SERVICE_MAX_WAIT_US ? IRR_BUS_SERVICE_MAX_WAIT_US
                                              : value;
}

/**
 * @brief Clamp a non-negative duration to the service maximum.
 * @param value     Candidate duration.
 * @param fallback  Value used when @p value is negative.
 * @return          Clamped duration.
 */
static irr_time_us bus_clamp_nonnegative(irr_time_us value,
                                         irr_time_us fallback)
{
    if (value < 0) {
        return fallback;
    }
    return value > IRR_BUS_SERVICE_MAX_WAIT_US ? IRR_BUS_SERVICE_MAX_WAIT_US
                                              : value;
}

/** @brief Test whether a priority class is defined. */
bool irr_bus_class_valid(irr_bus_class_t cls)
{
    return cls == IRR_BUS_CLASS_SAFETY || cls == IRR_BUS_CLASS_CONTROL ||
           cls == IRR_BUS_CLASS_POLL;
}

/** @brief Fill a configuration with the documented defaults. */
void irr_bus_service_config_default(irr_bus_service_config_t *cfg)
{
    if (cfg == NULL) {
        return;
    }
    cfg->response_timeout_us = IRR_BUS_SERVICE_DEFAULT_RESPONSE_TIMEOUT_US;
    cfg->send_timeout_us = IRR_BUS_SERVICE_DEFAULT_SEND_TIMEOUT_US;
    cfg->turnaround_us = IRR_BUS_SERVICE_DEFAULT_TURNAROUND_US;
    cfg->send_backoff_us = IRR_BUS_SERVICE_DEFAULT_SEND_BACKOFF_US;
    cfg->rx_grace_us = IRR_BUS_SERVICE_DEFAULT_RX_GRACE_US;
    cfg->send_retry_limit = IRR_BUS_SERVICE_DEFAULT_SEND_RETRY_LIMIT;
}

/**
 * @brief Clamp and validate configuration values.
 * @param cfg  Caller configuration, or NULL for defaults.
 * @return     Normalised configuration.
 */
static irr_bus_service_config_t bus_config_normalize(
    const irr_bus_service_config_t *cfg)
{
    irr_bus_service_config_t out;

    if (cfg == NULL) {
        irr_bus_service_config_default(&out);
        return out;
    }

    out = *cfg;
    out.response_timeout_us = bus_clamp_positive(
        out.response_timeout_us, IRR_BUS_SERVICE_DEFAULT_RESPONSE_TIMEOUT_US);
    out.send_timeout_us = bus_clamp_positive(
        out.send_timeout_us, IRR_BUS_SERVICE_DEFAULT_SEND_TIMEOUT_US);
    out.turnaround_us = bus_clamp_nonnegative(
        out.turnaround_us, IRR_BUS_SERVICE_DEFAULT_TURNAROUND_US);
    out.send_backoff_us = bus_clamp_nonnegative(
        out.send_backoff_us, IRR_BUS_SERVICE_DEFAULT_SEND_BACKOFF_US);
    out.rx_grace_us =
        bus_clamp_nonnegative(out.rx_grace_us,
                              IRR_BUS_SERVICE_DEFAULT_RX_GRACE_US);
    if (out.response_timeout_us < out.turnaround_us) {
        out.response_timeout_us = out.turnaround_us;
    }
    if (out.send_timeout_us < out.turnaround_us) {
        out.send_timeout_us = out.turnaround_us;
    }
    if (out.send_retry_limit > IRR_BUS_SERVICE_MAX_SEND_RETRY_LIMIT) {
        out.send_retry_limit = IRR_BUS_SERVICE_MAX_SEND_RETRY_LIMIT;
    }
    return out;
}

/**
 * @brief Clear the active transaction back to the idle state.
 * @param service  Service state.
 */
static void bus_active_clear(irr_bus_service_t *service)
{
    memset(&service->active, 0, sizeof(service->active));
    service->active.state = IRR_BUS_TXN_IDLE;
}

/**
 * @brief Insert a request into the fixed queue in class priority order.
 * @param service  Service state.
 * @param request  Request to copy in.
 */
static void bus_queue_insert(irr_bus_service_t *service,
                             const irr_bus_request_t *request)
{
    uint8_t pos = service->queue_count;
    uint8_t i;

    for (i = 0u; i < service->queue_count; i++) {
        if (service->queue[i].cls > request->cls) {
            pos = i;
            break;
        }
    }
    for (i = service->queue_count; i > pos; i--) {
        service->queue[i] = service->queue[i - 1u];
    }
    service->queue[pos] = *request;
    service->queue_count++;
}

/**
 * @brief Validate a submission request.
 * @param request  Request.
 * @return         true when the class, destination and types are valid.
 */
static bool bus_request_valid(const irr_bus_request_t *request)
{
    if (request == NULL || !irr_bus_class_valid(request->cls)) {
        return false;
    }
    if (request->dst < IRR_LINK_ADDR_MIN ||
        request->dst > IRR_LINK_ADDR_MAX) {
        return false;
    }
    if (request->msg.type >= IRR_MSG_COUNT) {
        return false;
    }
    if (request->expected_type != IRR_MSG_COUNT &&
        request->expected_type >= IRR_MSG_COUNT) {
        return false;
    }
    if (request->queued_deadline_us != 0 &&
        !bus_time_valid(request->queued_deadline_us)) return false;
    return true;
}

/** @brief Initialise a bus service with a normalised configuration. */
void irr_bus_service_init(irr_bus_service_t *service, irr_master_t *master,
                          const irr_bus_service_config_t *cfg)
{
    if (service == NULL) {
        return;
    }
    memset(service, 0, sizeof(*service));
    service->master = master;
    service->config = bus_config_normalize(cfg);
    service->active.state = IRR_BUS_TXN_IDLE;
}

/** @brief Install the cancellation notifier (NULL clears it). */
void irr_bus_service_set_cancel_notifier(irr_bus_service_t *service,
                                         irr_bus_cancel_fn fn, void *ctx)
{
    if (service == NULL) {
        return;
    }
    service->on_cancel = fn;
    service->on_cancel_ctx = ctx;
}

/**
 * @brief Build a completion from a queued request.
 * @param out      Completion to fill.
 * @param request  Source request.
 * @param event    Completion event.
 * @param reason   Cancellation reason.
 */
static void bus_completion_from_request(irr_bus_completion_t *out,
                                        const irr_bus_request_t *request,
                                        irr_bus_event_t event,
                                        irr_bus_cancel_reason_t reason)
{
    memset(out, 0, sizeof(*out));
    out->event = event;
    out->cancel_reason = reason;
    out->cls = request->cls;
    out->dst = request->dst;
    out->request_type = request->msg.type;
    out->expected_type = request->expected_type;
    out->tag = request->tag;
}

/**
 * @brief Build a completion from the active transaction.
 * @param out       Completion to fill.
 * @param active    Source transaction.
 * @param event     Completion event.
 * @param reason    Cancellation reason.
 * @param response  Accepted response, or NULL.
 */
static void bus_completion_from_active(irr_bus_completion_t *out,
                                       const irr_bus_active_t *active,
                                       irr_bus_event_t event,
                                       irr_bus_cancel_reason_t reason,
                                       const irr_msg_t *response)
{
    bus_completion_from_request(out, &active->request, event, reason);
    out->session = active->token_session;
    out->seq = active->token_seq;
    out->attempts = active->attempts;
    out->has_response = response != NULL;
    if (response != NULL) {
        out->response = *response;
    }
}

/** @brief Submit a request, applying safety preemption and purge rules. */
irr_bus_submit_result_t irr_bus_service_submit(irr_bus_service_t *service,
                                               const irr_bus_request_t *request)
{
    irr_bus_completion_t cancelled[IRR_BUS_CANCEL_BATCH];
    size_t cancelled_count = 0u;
    uint8_t i;
    bool cancel_active = false;
    bool cancel_queued = false;

    if (service == NULL || service->master == NULL ||
        !bus_request_valid(request)) {
        return IRR_BUS_SUBMIT_INVALID;
    }
    if (service->fault_latched) {
        return IRR_BUS_SUBMIT_FAULT;
    }

    if (request->cls == IRR_BUS_CLASS_SAFETY) {
        cancel_active = service->active.state != IRR_BUS_TXN_IDLE &&
                        service->active.request.cls != IRR_BUS_CLASS_SAFETY;
        for (i = 0u; i < service->queue_count; i++) {
            if (service->queue[i].cls != IRR_BUS_CLASS_SAFETY) {
                cancel_queued = true;
                break;
            }
        }
        if (service->queue_count == IRR_BUS_SERVICE_QUEUE_DEPTH &&
            !cancel_queued) {
            return IRR_BUS_SUBMIT_FULL;
        }
        if ((cancel_active || cancel_queued) && service->on_cancel == NULL) {
            return IRR_BUS_SUBMIT_NO_NOTIFIER;
        }
    } else if (service->queue_count == IRR_BUS_SERVICE_QUEUE_DEPTH) {
        return IRR_BUS_SUBMIT_FULL;
    }

    if (cancel_active) {
        bus_completion_from_active(&cancelled[cancelled_count],
                                   &service->active, IRR_BUS_EVENT_CANCELLED,
                                   IRR_BUS_CANCEL_PREEMPTED, NULL);
        cancelled_count++;
    }

    if (cancel_queued) {
        uint8_t write = 0u;

        for (i = 0u; i < service->queue_count; i++) {
            if (service->queue[i].cls == IRR_BUS_CLASS_SAFETY) {
                service->queue[write++] = service->queue[i];
            } else {
                bus_completion_from_request(
                    &cancelled[cancelled_count], &service->queue[i],
                    IRR_BUS_EVENT_CANCELLED, IRR_BUS_CANCEL_SAFETY_PURGE);
                cancelled_count++;
                bus_count(&service->purged);
            }
        }
        service->queue_count = write;
    }

    if (cancel_active) {
        if (bus_request_expects_response(&service->active.request)) {
            if (service->active.state == IRR_BUS_TXN_WAIT_RESPONSE) {
                service->quiet_until_us = bus_later(
                    service->quiet_until_us,
                    irr_time_add_us(service->active.wait_deadline_us,
                                    service->config.turnaround_us));
            } else if (service->active.state ==
                       IRR_BUS_TXN_WAIT_TX_COMPLETE) {
                service->preempt_response_after_tx = true;
            }
        }
        if (service->active.tx_in_flight ||
            service->preempt_response_after_tx) {
            bus_begin_settle(service, IRR_TIME_NEVER);
        }
        bus_count(&service->preempted);
        bus_active_clear(service);
    }

    bus_queue_insert(service, request);
    bus_count(&service->submitted);

    for (i = 0u; i < cancelled_count; i++) {
        service->on_cancel(service->on_cancel_ctx, &cancelled[i]);
    }

    return IRR_BUS_SUBMIT_OK;
}

/**
 * @brief Finish the active transaction with an event and completion.
 * @param service   Service state.
 * @param event     Completion event.
 * @param reason    Cancellation reason.
 * @param response  Accepted response, or NULL.
 * @param out       Receives the completion (may be NULL).
 * @return          @p event.
 */
static irr_bus_event_t bus_finish(irr_bus_service_t *service,
                                  irr_bus_event_t event,
                                  irr_bus_cancel_reason_t reason,
                                  const irr_msg_t *response,
                                  irr_bus_completion_t *out)
{
    if (out != NULL) {
        bus_completion_from_active(out, &service->active, event, reason,
                                   response);
    }
    bus_active_clear(service);
    return event;
}

/**
 * @brief Latch a bus fault, cancelling active and queued work.
 * @param service  Service state.
 * @param reason   Fault reason.
 * @param out      Receives the fault completion.
 * @return         @ref IRR_BUS_EVENT_BUS_FAULT.
 */
static irr_bus_event_t bus_latch_fault(irr_bus_service_t *service,
                                       irr_bus_fault_reason_t reason,
                                       irr_bus_completion_t *out)
{
    irr_bus_completion_t cancelled[IRR_BUS_CANCEL_BATCH];
    size_t cancelled_count = 0u;
    uint8_t i;

    if (service->active.state != IRR_BUS_TXN_IDLE) {
        bus_completion_from_active(&cancelled[cancelled_count],
                                   &service->active, IRR_BUS_EVENT_CANCELLED,
                                   IRR_BUS_CANCEL_BUS_FAULT, NULL);
        cancelled_count++;
    }
    for (i = 0u; i < service->queue_count; i++) {
        bus_completion_from_request(&cancelled[cancelled_count],
                                    &service->queue[i],
                                    IRR_BUS_EVENT_CANCELLED,
                                    IRR_BUS_CANCEL_BUS_FAULT);
        cancelled_count++;
    }

    bus_active_clear(service);
    service->queue_count = 0u;
    service->tx_settle_pending = false;
    service->preempt_response_after_tx = false;
    service->fault_latched = true;
    service->fault_reason = reason;

    if (out != NULL) {
        memset(out, 0, sizeof(*out));
        out->event = IRR_BUS_EVENT_BUS_FAULT;
        out->fault_reason = reason;
    }
    if (service->on_cancel != NULL) {
        for (i = 0u; i < cancelled_count; i++) {
            cancelled[i].fault_reason = reason;
            service->on_cancel(service->on_cancel_ctx, &cancelled[i]);
        }
    }
    return IRR_BUS_EVENT_BUS_FAULT;
}

/**
 * @brief Correlate a received frame against the active request.
 * @param service  Service state.
 * @param msg      Decoded message.
 * @param meta     Frame metadata.
 * @param now_us   Current monotonic instant.
 * @param out      Receives a completion on success.
 * @return         Completion event, or @ref IRR_BUS_EVENT_NONE.
 */
static irr_bus_event_t bus_handle_rx(irr_bus_service_t *service,
                                     const irr_msg_t *msg,
                                     const irr_master_rx_meta_t *meta,
                                     irr_time_us now_us,
                                     irr_bus_completion_t *out)
{
    irr_bus_active_t *a = &service->active;

    service->not_before_us =
        irr_time_add_us(now_us, service->config.turnaround_us);

    if (meta->dst != service->master->addr) {
        bus_count(&service->responses_wrong_destination);
        bus_count(&service->responses_rejected);
        return IRR_BUS_EVENT_NONE;
    }
    if (a->state != IRR_BUS_TXN_WAIT_RESPONSE) {
        bus_count(&service->responses_unsolicited);
        bus_count(&service->responses_rejected);
        return IRR_BUS_EVENT_NONE;
    }
    if (meta->src != a->request.dst) {
        bus_count(&service->responses_wrong_source);
        bus_count(&service->responses_rejected);
        return IRR_BUS_EVENT_NONE;
    }
    if (!a->token_valid || meta->session != a->token_session ||
        meta->seq != a->token_seq) {
        bus_count(&service->responses_wrong_token);
        bus_count(&service->responses_rejected);
        return IRR_BUS_EVENT_NONE;
    }
    if (msg->type != a->request.expected_type) {
        bus_count(&service->responses_wrong_type);
        bus_count(&service->responses_rejected);
        return IRR_BUS_EVENT_NONE;
    }
    bool identity_matches = true;
    if (msg->type == IRR_MSG_COMMAND_RESULT) {
        uint64_t operation_id = 0;
        switch (a->request.msg.type) {
        case IRR_MSG_OPEN: operation_id = a->request.msg.u.vc_open.operation_id; break;
        case IRR_MSG_CLOSE: operation_id = a->request.msg.u.vc_close.operation_id; break;
        case IRR_MSG_VC_RENEW: operation_id = a->request.msg.u.vc_renew.operation_id; break;
        case IRR_MSG_PC_START: operation_id = a->request.msg.u.pc_start.operation_id; break;
        case IRR_MSG_PC_STOP: operation_id = a->request.msg.u.pc_stop.operation_id; break;
        case IRR_MSG_PC_RENEW: operation_id = a->request.msg.u.pc_renew.operation_id; break;
        default: break;
        }
        /* STOP_ALL returns the observed operation, not a scoped request ID. */
        identity_matches = msg->u.command_result.command == a->request.msg.type &&
            (a->request.msg.type == IRR_MSG_STOP_ALL ||
             msg->u.command_result.operation_id == operation_id);
    } else if (a->request.match_operation) {
        identity_matches =
            (msg->type == IRR_MSG_PC_STATUS_ACK &&
             msg->u.pc_status_ack.operation_id == a->request.operation_id) ||
            (msg->type == IRR_MSG_STATUS_ACK &&
             msg->u.status_ack.operation_id == a->request.operation_id);
    }
    if (!identity_matches) {
        bus_count(&service->responses_wrong_operation);
        bus_count(&service->responses_rejected);
        return IRR_BUS_EVENT_NONE;
    }
    if (irr_time_compare(now_us,
                         irr_time_add_us(a->tx_complete_us,
                                         service->config.turnaround_us)) < 0) {
        bus_count(&service->responses_early);
    }

    bus_count(&service->responses_accepted);
    bus_count(&service->completed);
    return bus_finish(service, IRR_BUS_EVENT_COMPLETE, IRR_BUS_CANCEL_NONE,
                      msg, out);
}

/**
 * @brief Drain buffered RX and process at most one correlated response.
 * @param service  Service state.
 * @param now_us   Current monotonic instant.
 * @param out      Receives a completion.
 * @return         Completion event, or @ref IRR_BUS_EVENT_NONE.
 */
static irr_bus_event_t bus_drain_rx(irr_bus_service_t *service,
                                    irr_time_us now_us,
                                    irr_bus_completion_t *out)
{
    bool had_bytes = false;
    irr_msg_t msg;
    irr_master_rx_meta_t meta;
    size_t remaining_reads = IRR_BUS_SERVICE_RX_BUDGET;

    while (remaining_reads) {
        size_t available =
            service->master->link->rx_available(service->master->link->ctx);
        if (available == 0u) {
            break;
        }
        had_bytes = true;
        memset(&msg, 0, sizeof(msg));
        memset(&meta, 0, sizeof(meta));
        if (!irr_master_receive_meta_budget(service->master, &msg, &meta, &remaining_reads)) {
            break;
        }
        irr_bus_event_t event = bus_handle_rx(service, &msg, &meta, now_us, out);
        if (event != IRR_BUS_EVENT_NONE) {
            return event;
        }
    }

    if (!had_bytes) {
        memset(&msg, 0, sizeof(msg));
        memset(&meta, 0, sizeof(meta));
        if (irr_master_receive_meta_budget(service->master, &msg, &meta, &remaining_reads)) {
            return bus_handle_rx(service, &msg, &meta, now_us, out);
        }
    }

    return IRR_BUS_EVENT_NONE;
}

/**
 * @brief Test whether a request waits for a response.
 * @param request  Request.
 * @return         true when an expected response type is set.
 */
static bool bus_request_expects_response(const irr_bus_request_t *request)
{
    return request->expected_type != IRR_MSG_COUNT;
}

/**
 * @brief Test whether RX bytes or a partial frame are buffered.
 * @param service  Service state.
 * @return         true when RX work is pending.
 */
static bool bus_rx_pending(const irr_bus_service_t *service)
{
    if (service->master->link->rx_available(service->master->link->ctx) != 0u) {
        return true;
    }
    return service->master->parser.len != 0u;
}

/** @brief Advance RX, timeout and transmit state by one step. */
irr_bus_event_t irr_bus_service_step(irr_bus_service_t *service,
                                     irr_time_us now_us,
                                     irr_bus_completion_t *out)
{
    irr_bus_active_t *a;
    irr_bus_event_t event;
    bool link_idle;

    if (out != NULL) {
        memset(out, 0, sizeof(*out));
    }
    if (service == NULL || service->master == NULL ||
        !bus_time_valid(now_us) || service->fault_latched) {
        return IRR_BUS_EVENT_NONE;
    }

    a = &service->active;
    link_idle = service->master->link->idle(service->master->link->ctx);

    if (service->tx_settle_pending) {
        if (link_idle) {
            service->tx_settle_pending = false;
            service->not_before_us = bus_later(
                service->not_before_us,
                irr_time_add_us(now_us, service->config.turnaround_us));
            if (service->preempt_response_after_tx) {
                service->preempt_response_after_tx = false;
                service->quiet_until_us = bus_later(
                    service->quiet_until_us,
                    irr_time_add_us(
                        irr_time_add_us(now_us,
                                        service->config.response_timeout_us),
                        service->config.turnaround_us));
                if (a->state == IRR_BUS_TXN_WAIT_SEND) {
                    irr_time_us earliest =
                        bus_later(now_us,
                                  bus_later(service->not_before_us,
                                            service->quiet_until_us));
                    a->wait_deadline_us = bus_later(
                        a->wait_deadline_us,
                        irr_time_add_us(earliest,
                                        service->config.send_timeout_us));
                }
            }
        } else {
            if (service->tx_settle_deadline_us == IRR_TIME_NEVER) {
                service->tx_settle_deadline_us =
                    irr_time_add_us(now_us, service->config.send_timeout_us);
            }
            if (irr_time_compare(now_us,
                                 service->tx_settle_deadline_us) >= 0) {
                return bus_latch_fault(service,
                                       IRR_BUS_FAULT_TX_SETTLE_TIMEOUT, out);
            }
        }
    }

    if (a->state == IRR_BUS_TXN_WAIT_TX_COMPLETE) {
        if (link_idle) {
            a->tx_in_flight = false;
            a->tx_complete_us = now_us;
            service->not_before_us =
                irr_time_add_us(now_us, service->config.turnaround_us);
            if (bus_request_expects_response(&a->request)) {
                a->state = IRR_BUS_TXN_WAIT_RESPONSE;
                a->wait_deadline_us =
                    irr_time_add_us(now_us,
                                    service->config.response_timeout_us);
                a->grace_deadline_us = IRR_TIME_NEVER;
            } else {
                bus_count(&service->completed);
                return bus_finish(service, IRR_BUS_EVENT_COMPLETE,
                                  IRR_BUS_CANCEL_NONE, NULL, out);
            }
        } else if (irr_time_compare(now_us, a->wait_deadline_us) >= 0) {
            bus_begin_settle(
                service,
                irr_time_add_us(now_us, service->config.send_timeout_us));
            bus_count(&service->send_timeouts);
            return bus_finish(service, IRR_BUS_EVENT_SEND_UNCERTAIN,
                              IRR_BUS_CANCEL_NONE, NULL, out);
        }
    }

    event = bus_drain_rx(service, now_us, out);
    if (service->master->rx_contract_fault)
        return bus_latch_fault(service, IRR_BUS_FAULT_RX_CONTRACT, out);
    if (event != IRR_BUS_EVENT_NONE) {
        return event;
    }

    if (a->state == IRR_BUS_TXN_WAIT_RESPONSE &&
        irr_time_compare(now_us, a->wait_deadline_us) >= 0) {
        if (bus_rx_pending(service)) {
            if (a->grace_deadline_us == IRR_TIME_NEVER) {
                a->grace_deadline_us =
                    irr_time_add_us(a->wait_deadline_us,
                                    service->config.rx_grace_us);
            }
            if (irr_time_compare(now_us, a->grace_deadline_us) < 0) {
                return IRR_BUS_EVENT_NONE;
            }
            irr_stream_parser_init(&service->master->parser,
                                   IRR_MASTER_IDLE_GAP);
        }
        bus_count(&service->timeouts);
        return bus_finish(service, IRR_BUS_EVENT_TIMEOUT, IRR_BUS_CANCEL_NONE,
                          NULL, out);
    }

    /* Queued work can expire even while a higher class owns the wire. It has
     * accepted zero bytes, so expiry is a failed send, not uncertain delivery. */
    for (uint8_t i = 0; i < service->queue_count; ++i) {
        const irr_bus_request_t *request = &service->queue[i];
        if (request->queued_deadline_us == 0 ||
            now_us < request->queued_deadline_us) continue;
        if (out != NULL)
            bus_completion_from_request(out, request, IRR_BUS_EVENT_SEND_FAILED,
                                        IRR_BUS_CANCEL_NONE);
        for (uint8_t j = i + 1; j < service->queue_count; ++j)
            service->queue[j - 1] = service->queue[j];
        --service->queue_count;
        bus_count(&service->send_timeouts);
        return IRR_BUS_EVENT_SEND_FAILED;
    }

    if (a->state == IRR_BUS_TXN_IDLE) {
        if (service->queue_count == 0u) {
            return IRR_BUS_EVENT_NONE;
        }
        a->request = service->queue[0];
        {
            uint8_t i;
            for (i = 1u; i < service->queue_count; i++) {
                service->queue[i - 1u] = service->queue[i];
            }
        }
        service->queue_count--;
        a->state = IRR_BUS_TXN_WAIT_SEND;
        a->token_valid = false;
        a->token_session = 0u;
        a->token_seq = 0u;
        a->tx_in_flight = false;
        a->attempts = 0u;
        a->send_failures = 0u;
        a->tx_complete_us = IRR_TIME_NEVER;
        a->grace_deadline_us = IRR_TIME_NEVER;
        a->next_send_us = now_us;
        {
            irr_time_us earliest =
                bus_later(now_us,
                          bus_later(service->not_before_us,
                                    service->quiet_until_us));
            a->wait_deadline_us =
                irr_time_add_us(earliest, service->config.send_timeout_us);
            if (a->request.queued_deadline_us != 0 &&
                a->request.queued_deadline_us < a->wait_deadline_us)
                a->wait_deadline_us = a->request.queued_deadline_us;
        }
    }

    if (a->state != IRR_BUS_TXN_WAIT_SEND) {
        return IRR_BUS_EVENT_NONE;
    }
    if (irr_time_compare(now_us, a->wait_deadline_us) >= 0) {
        bus_count(&service->send_timeouts);
        return bus_finish(service, IRR_BUS_EVENT_SEND_FAILED,
                          IRR_BUS_CANCEL_NONE, NULL, out);
    }
    if (irr_time_compare(now_us, a->next_send_us) < 0 ||
        irr_time_compare(now_us, service->not_before_us) < 0 ||
        irr_time_compare(now_us, service->quiet_until_us) < 0) {
        return IRR_BUS_EVENT_NONE;
    }
    if (!irr_master_tokens_available(service->master))
        return bus_latch_fault(service, IRR_BUS_FAULT_TOKEN_UNAVAILABLE, out);
    if (!link_idle) {
        return IRR_BUS_EVENT_NONE;
    }

    uint16_t session = 0u;
    uint16_t seq = 0u;
    irr_master_tx_result_t tx_result = irr_master_send_msg_token_status(
        service->master, a->request.dst, &a->request.msg, &session, &seq);

    if (tx_result == IRR_MASTER_TX_EXHAUSTED || tx_result == IRR_MASTER_TX_INVALID_SESSION)
        return bus_latch_fault(service, IRR_BUS_FAULT_TOKEN_UNAVAILABLE, out);
    if (tx_result == IRR_MASTER_TX_LINK_FAULT)
        return bus_latch_fault(service, IRR_BUS_FAULT_RX_CONTRACT, out);

    if (tx_result == IRR_MASTER_TX_BUSY) {
        return IRR_BUS_EVENT_NONE;
    }
    if (tx_result == IRR_MASTER_TX_REJECTED) {
        bus_count(&service->send_failures);
        a->send_failures++;
        if (a->send_failures > service->config.send_retry_limit) {
            return bus_finish(service, IRR_BUS_EVENT_SEND_FAILED,
                              IRR_BUS_CANCEL_NONE, NULL, out);
        }
        a->next_send_us =
            irr_time_add_us(now_us, service->config.send_backoff_us);
        return IRR_BUS_EVENT_NONE;
    }
    if (tx_result == IRR_MASTER_TX_PARTIAL) {
        bus_count(&service->send_failures);
        bus_begin_settle(
            service,
            irr_time_add_us(now_us, service->config.send_timeout_us));
        return bus_finish(service, IRR_BUS_EVENT_SEND_UNCERTAIN,
                          IRR_BUS_CANCEL_NONE, NULL, out);
    }
    if (tx_result != IRR_MASTER_TX_OK) {
        bus_count(&service->send_failures);
        return bus_finish(service, IRR_BUS_EVENT_SEND_FAILED,
                          IRR_BUS_CANCEL_NONE, NULL, out);
    }

    a->token_session = session;
    a->token_seq = seq;
    a->token_valid = true;
    a->attempts++;
    a->send_failures = 0u;
    a->tx_in_flight = true;
    a->state = IRR_BUS_TXN_WAIT_TX_COMPLETE;
    a->wait_deadline_us =
        irr_time_add_us(now_us, service->config.send_timeout_us);
    return IRR_BUS_EVENT_NONE;
}

/** @brief Test whether the service is idle and fault-free. */
bool irr_bus_service_idle(const irr_bus_service_t *service)
{
    return service != NULL && !service->fault_latched &&
           service->active.state == IRR_BUS_TXN_IDLE &&
           service->queue_count == 0u && !service->tx_settle_pending;
}

/** @brief Number of queued requests. */
uint8_t irr_bus_service_queued(const irr_bus_service_t *service)
{
    return service == NULL ? 0u : service->queue_count;
}

/** @brief Test whether a bus fault is latched. */
bool irr_bus_service_faulted(const irr_bus_service_t *service)
{
    return service != NULL && service->fault_latched;
}
