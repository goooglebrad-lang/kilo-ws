/**
 * @file pc_status_poll.c
 * @brief Implementation of the bounded PC_STATUS poll scheduler (see
 *        pc_status_poll.h).
 *
 * @req COM-T-009
 */

#include "shared/comm/pc_status_poll.h"

#include <string.h>

/**
 * @brief Test whether a monotonic instant is usable.
 * @param t  Instant.
 * @return   true when non-negative and finite.
 */
static bool poll_time_valid(irr_time_us t)
{
    return t >= 0 && t < IRR_TIME_NEVER;
}

/**
 * @brief Increment a counter with saturation.
 * @param counter  Counter to increment.
 */
static void poll_count(uint32_t *counter)
{
    if (*counter != UINT32_MAX) {
        (*counter)++;
    }
}

/**
 * @brief Initial send-failure backoff (at most one poll period).
 * @param period_us  Poll period.
 * @return           Backoff duration.
 */
static irr_time_us poll_initial_backoff(irr_time_us period_us)
{
    return period_us < IRR_PC_STATUS_POLL_BACKOFF_MIN_US
               ? period_us
               : IRR_PC_STATUS_POLL_BACKOFF_MIN_US;
}

/**
 * @brief Double a backoff, capped at the poll period.
 * @param backoff_us  Current backoff.
 * @param period_us   Poll period cap.
 * @return            Next backoff.
 */
static irr_time_us poll_grow_backoff(irr_time_us backoff_us,
                                     irr_time_us period_us)
{
    if (backoff_us >= period_us) {
        return period_us;
    }
    if (backoff_us > period_us / 2) {
        return period_us;
    }
    return backoff_us * 2;
}

/** @brief Initialise the poll scheduler and clamp invalid timing values. */
void irr_pc_status_poll_init(irr_pc_status_poll_t *p, irr_time_us period_us,
                             irr_time_us timeout_us)
{
    if (p == NULL) {
        return;
    }
    memset(p, 0, sizeof(*p));
    if (period_us <= 0) {
        period_us = IRR_PC_STATUS_POLL_DEFAULT_PERIOD_US;
    }
    if (timeout_us <= 0) {
        timeout_us = IRR_PC_STATUS_POLL_DEFAULT_TIMEOUT_US;
    }
    if (timeout_us > period_us) {
        timeout_us = period_us;
    }
    p->period_us = period_us;
    p->timeout_us = timeout_us;
    p->backoff_us = poll_initial_backoff(period_us);
    p->operation_id = IRR_OPERATION_ID_NONE;
    p->last_result = IRR_PC_STATUS_RX_IDLE;
}

/** @brief Track the current operation, resetting state on a change. */
void irr_pc_status_poll_track(irr_pc_status_poll_t *p,
                              irr_operation_id_t operation_id,
                              irr_time_us now_us)
{
    if (p == NULL) {
        return;
    }
    if (!irr_operation_id_valid(operation_id)) {
        irr_pc_status_poll_stop(p);
        return;
    }
    if (p->active && p->operation_id == operation_id) {
        return;
    }

    p->operation_id = operation_id;
    p->active = true;
    p->awaiting = false;
    p->have_response = false;
    p->token_valid = false;
    p->send_retry_pending = false;
    p->token_session = 0;
    p->token_seq = 0;
    p->sent_us = 0;
    p->response_us = 0;
    p->backoff_us = poll_initial_backoff(p->period_us);
    p->next_poll_us = poll_time_valid(now_us) ? now_us : IRR_TIME_NEVER;
    p->last_result = IRR_PC_STATUS_RX_NOT_POLLED;
}

/** @brief Stop polling and clear the outstanding request. */
void irr_pc_status_poll_stop(irr_pc_status_poll_t *p)
{
    if (p == NULL) {
        return;
    }
    p->operation_id = IRR_OPERATION_ID_NONE;
    p->active = false;
    p->awaiting = false;
    p->have_response = false;
    p->token_valid = false;
    p->send_retry_pending = false;
    p->token_session = 0;
    p->token_seq = 0;
    p->sent_us = 0;
    p->response_us = 0;
    p->next_poll_us = 0;
    p->last_result = IRR_PC_STATUS_RX_IDLE;
}

/** @brief Test whether a poll may be sent now. */
bool irr_pc_status_poll_due(const irr_pc_status_poll_t *p, irr_time_us now_us)
{
    if (p == NULL || !p->active || !poll_time_valid(now_us)) {
        return false;
    }
    if (p->awaiting) {
        const irr_time_us timeout_at =
            irr_time_add_us(p->sent_us, p->timeout_us);
        if (irr_time_compare(now_us, timeout_at) < 0) {
            return false;
        }
    }
    return irr_time_compare(now_us, p->next_poll_us) >= 0;
}

/** @brief Choose the poll slot relative to a pending command. */
irr_pc_status_poll_slot_t irr_pc_status_poll_slot(
    const irr_pc_status_poll_t *p, irr_time_us now_us, bool command_pending)
{
    if (!irr_pc_status_poll_due(p, now_us)) {
        return IRR_PC_STATUS_SLOT_NONE;
    }
    if (command_pending && p->send_retry_pending) {
        return IRR_PC_STATUS_SLOT_BEFORE_COMMAND;
    }
    return IRR_PC_STATUS_SLOT_AFTER_COMMAND;
}

/** @brief Record a transmitted poll and its frame token. */
void irr_pc_status_poll_note_sent(irr_pc_status_poll_t *p, uint16_t session,
                                  uint16_t seq, irr_time_us now_us)
{
    if (p == NULL || !p->active || !poll_time_valid(now_us)) {
        return;
    }
    p->awaiting = true;
    p->token_valid = true;
    p->send_retry_pending = false;
    p->token_session = session;
    p->token_seq = seq;
    p->sent_us = now_us;
    p->next_poll_us = irr_time_add_us(now_us, p->period_us);
    p->backoff_us = poll_initial_backoff(p->period_us);
    poll_count(&p->polls_sent);
}

/** @brief Record a failed send and schedule a bounded exponential backoff. */
void irr_pc_status_poll_note_send_failed(irr_pc_status_poll_t *p,
                                         irr_time_us now_us)
{
    if (p == NULL || !p->active) {
        return;
    }

    p->awaiting = false;
    p->token_valid = false;
    p->send_retry_pending = true;
    p->token_session = 0;
    p->token_seq = 0;
    poll_count(&p->send_failures);

    if (!poll_time_valid(now_us)) {
        p->next_poll_us = IRR_TIME_NEVER;
        return;
    }

    irr_time_us delay = p->backoff_us;
    if (delay <= 0) {
        delay = p->period_us;
    }
    p->next_poll_us = irr_time_add_us(now_us, delay);
    p->backoff_us = poll_grow_backoff(delay, p->period_us);
}

/** @brief Correlate a PC_STATUS_ACK against the outstanding poll token. */
irr_pc_status_rx_t irr_pc_status_poll_note_status(
    irr_pc_status_poll_t *p, irr_operation_id_t operation_id, uint16_t session,
    uint16_t seq, irr_time_us now_us)
{
    irr_pc_status_rx_t result;

    if (p == NULL) {
        return IRR_PC_STATUS_RX_INVALID;
    }
    if (!poll_time_valid(now_us)) {
        result = IRR_PC_STATUS_RX_INVALID;
    } else if (!irr_operation_id_valid(operation_id)) {
        result = IRR_PC_STATUS_RX_MISMATCH;
    } else if (!p->active) {
        result = IRR_PC_STATUS_RX_IDLE;
    } else if (operation_id != p->operation_id) {
        result = IRR_PC_STATUS_RX_MISMATCH;
    } else if (!p->awaiting) {
        result = IRR_PC_STATUS_RX_NOT_POLLED;
    } else if (!p->token_valid || session != p->token_session ||
               seq != p->token_seq) {
        poll_count(&p->responses_token_mismatch);
        result = IRR_PC_STATUS_RX_TOKEN_MISMATCH;
    } else if (irr_time_compare(
                   now_us, irr_time_add_us(p->sent_us, p->timeout_us)) >= 0) {
        p->awaiting = false;
        p->token_valid = false;
        poll_count(&p->responses_stale);
        result = IRR_PC_STATUS_RX_STALE;
    } else {
        p->awaiting = false;
        p->token_valid = false;
        p->have_response = true;
        p->response_us = now_us;
        poll_count(&p->responses_accepted);
        result = IRR_PC_STATUS_RX_ACCEPTED;
    }

    if (result != IRR_PC_STATUS_RX_ACCEPTED) {
        poll_count(&p->responses_rejected);
    }
    p->last_result = result;
    return result;
}

/** @brief Test whether a sufficiently fresh accepted response exists. */
bool irr_pc_status_poll_fresh(const irr_pc_status_poll_t *p, irr_time_us now_us,
                              irr_time_us max_age_us)
{
    if (p == NULL || !p->active || !p->have_response ||
        !poll_time_valid(now_us) || max_age_us < 0) {
        return false;
    }
    if (irr_time_compare(now_us, p->response_us) < 0) {
        return false;
    }
    return irr_time_between(p->response_us, now_us) <= max_age_us;
}
