#ifndef IRR_SHARED_COMM_PC_STATUS_POLL_H
#define IRR_SHARED_COMM_PC_STATUS_POLL_H

/*
 * Bounded PC_STATUS polling scheduler (focused GP-16 prerequisite).
 *
 * The master issues at most one outstanding PC_STATUS request for the active
 * operation and accepts a response only when it names that operation AND
 * carries the exact link session/sequence token assigned to that request. A
 * delayed ACK for an older poll of the same operation therefore cannot satisfy
 * a newer poll. Address/source validation stays with the caller
 * (CcuRuntime::acceptsStatusFrom).
 *
 * Polling is lower priority than actuation/safety traffic, but it is not
 * suppressed by a command that is retried every tick: the caller sends the
 * command first and may then use the bounded poll slot. Send failures back off
 * exponentially up to the poll period, so a busy/failed link cannot busy-loop.
 */

#include <stdbool.h>
#include <stdint.h>

#include "shared/control/operation.h"
#include "shared/control/time.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IRR_PC_STATUS_POLL_DEFAULT_PERIOD_US 1000000
#define IRR_PC_STATUS_POLL_DEFAULT_TIMEOUT_US 500000
#define IRR_PC_STATUS_POLL_BACKOFF_MIN_US 100000

typedef enum {
    IRR_PC_STATUS_SLOT_NONE = 0,
    IRR_PC_STATUS_SLOT_BEFORE_COMMAND = 1,
    IRR_PC_STATUS_SLOT_AFTER_COMMAND = 2
} irr_pc_status_poll_slot_t;

typedef enum {
    IRR_PC_STATUS_RX_ACCEPTED = 0,
    IRR_PC_STATUS_RX_IDLE = 1,          /* no active operation */
    IRR_PC_STATUS_RX_NOT_POLLED = 2,    /* no outstanding poll */
    IRR_PC_STATUS_RX_MISMATCH = 3,      /* absent or wrong operation identity */
    IRR_PC_STATUS_RX_STALE = 4,         /* arrived after its poll timeout */
    IRR_PC_STATUS_RX_INVALID = 5,       /* invalid caller time */
    IRR_PC_STATUS_RX_TOKEN_MISMATCH = 6 /* not the exact request token */
} irr_pc_status_rx_t;

typedef struct {
    irr_operation_id_t operation_id;
    irr_time_us period_us;
    irr_time_us timeout_us;
    irr_time_us next_poll_us;
    irr_time_us sent_us;
    irr_time_us response_us;
    irr_time_us backoff_us;

    uint16_t token_session;
    uint16_t token_seq;

    bool active;
    bool awaiting;
    bool have_response;
    bool token_valid;
    bool send_retry_pending;

    uint32_t polls_sent;
    uint32_t responses_accepted;
    uint32_t responses_rejected;
    uint32_t responses_stale;
    uint32_t responses_token_mismatch;
    uint32_t send_failures;

    irr_pc_status_rx_t last_result;
} irr_pc_status_poll_t;

void irr_pc_status_poll_init(irr_pc_status_poll_t *p, irr_time_us period_us,
                             irr_time_us timeout_us);

/* Track the runtime's current operation. A changed operation clears the
 * outstanding request/token, freshness, cadence and send backoff. An invalid
 * ID stops polling. */
void irr_pc_status_poll_track(irr_pc_status_poll_t *p,
                              irr_operation_id_t operation_id,
                              irr_time_us now_us);

void irr_pc_status_poll_stop(irr_pc_status_poll_t *p);

/* True only when a poll may be sent now. The caller must send any pending
 * actuation/safety command first; this predicate stays true so a command that
 * repeats every tick cannot starve polling. */
bool irr_pc_status_poll_due(const irr_pc_status_poll_t *p, irr_time_us now_us);

/* Choose the poll slot relative to a command when both are pending. A command
 * that repeats every tick normally keeps priority, but if poll transmission
 * has failed the poll gets one slot before the next command retry. */
irr_pc_status_poll_slot_t irr_pc_status_poll_slot(
    const irr_pc_status_poll_t *p, irr_time_us now_us, bool command_pending);

/* Record a successfully transmitted poll with the frame token assigned by the
 * link layer. Cadence is measured from this send. */
void irr_pc_status_poll_note_sent(irr_pc_status_poll_t *p, uint16_t session,
                                  uint16_t seq, irr_time_us now_us);

/* Record a failed poll transmission. Schedules a bounded backoff so the caller
 * does not retry on every tick. */
void irr_pc_status_poll_note_send_failed(irr_pc_status_poll_t *p,
                                         irr_time_us now_us);

/* Correlate a PC_STATUS_ACK. Only ACCEPTED updates freshness; mismatched,
 * wrong-token, unsolicited and timed-out responses leave freshness untouched. */
irr_pc_status_rx_t irr_pc_status_poll_note_status(
    irr_pc_status_poll_t *p, irr_operation_id_t operation_id, uint16_t session,
    uint16_t seq, irr_time_us now_us);

/* True only when the current operation has an accepted response no older than
 * max_age_us. */
bool irr_pc_status_poll_fresh(const irr_pc_status_poll_t *p, irr_time_us now_us,
                              irr_time_us max_age_us);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_PC_STATUS_POLL_H */
