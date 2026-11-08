#ifndef IRR_SHARED_COMM_PC_STATUS_POLL_H
#define IRR_SHARED_COMM_PC_STATUS_POLL_H

/**
 * @file pc_status_poll.h
 * @brief Bounded PC_STATUS polling scheduler (focused GP-16 prerequisite).
 *
 * @req COM-T-009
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

/** @brief Default poll period in microseconds. */
#define IRR_PC_STATUS_POLL_DEFAULT_PERIOD_US 1000000
/** @brief Default response timeout in microseconds. */
#define IRR_PC_STATUS_POLL_DEFAULT_TIMEOUT_US 500000
/** @brief Minimum send-failure backoff in microseconds. */
#define IRR_PC_STATUS_POLL_BACKOFF_MIN_US 100000

/** @brief Poll slot choice relative to a pending command. */
typedef enum {
    IRR_PC_STATUS_SLOT_NONE = 0,        /**< No poll slot. */
    IRR_PC_STATUS_SLOT_BEFORE_COMMAND = 1, /**< Poll before the next command. */
    IRR_PC_STATUS_SLOT_AFTER_COMMAND = 2   /**< Poll after the next command. */
} irr_pc_status_poll_slot_t;

/** @brief PC_STATUS_ACK correlation results. */
typedef enum {
    IRR_PC_STATUS_RX_ACCEPTED = 0,       /**< Accepted for the current operation. */
    IRR_PC_STATUS_RX_IDLE = 1,           /**< No active operation. */
    IRR_PC_STATUS_RX_NOT_POLLED = 2,     /**< No outstanding poll. */
    IRR_PC_STATUS_RX_MISMATCH = 3,       /**< Absent or wrong operation identity. */
    IRR_PC_STATUS_RX_STALE = 4,          /**< Arrived after its poll timeout. */
    IRR_PC_STATUS_RX_INVALID = 5,        /**< Invalid caller time. */
    IRR_PC_STATUS_RX_TOKEN_MISMATCH = 6  /**< Not the exact request token. */
} irr_pc_status_rx_t;

/** @brief Bounded PC_STATUS poll state. */
typedef struct {
    irr_operation_id_t operation_id; /**< Operation being polled. */
    irr_time_us period_us;           /**< Poll period. */
    irr_time_us timeout_us;          /**< Response timeout. */
    irr_time_us next_poll_us;        /**< Earliest next poll instant. */
    irr_time_us sent_us;             /**< Last successful send instant. */
    irr_time_us response_us;         /**< Last accepted response instant. */
    irr_time_us backoff_us;          /**< Current send-failure backoff. */

    uint16_t token_session;          /**< Outstanding request session token. */
    uint16_t token_seq;              /**< Outstanding request sequence token. */

    bool active;                     /**< Polling is tracked. */
    bool awaiting;                   /**< A poll is outstanding. */
    bool have_response;              /**< A response has been accepted. */
    bool token_valid;                /**< A token is installed. */
    bool send_retry_pending;         /**< A send retry is scheduled. */

    uint32_t polls_sent;             /**< Polls transmitted. */
    uint32_t responses_accepted;     /**< Responses accepted. */
    uint32_t responses_rejected;     /**< Responses rejected. */
    uint32_t responses_stale;        /**< Late responses. */
    uint32_t responses_token_mismatch; /**< Wrong-token responses. */
    uint32_t send_failures;          /**< Failed transmissions. */

    irr_pc_status_rx_t last_result;  /**< Last correlation result. */
} irr_pc_status_poll_t;

/**
 * @brief Initialise the poll scheduler.
 * @param p          Poll state.
 * @param period_us  Poll period.
 * @param timeout_us Response timeout.
 */
void irr_pc_status_poll_init(irr_pc_status_poll_t *p, irr_time_us period_us,
                             irr_time_us timeout_us);

/**
 * @brief Track the runtime's current operation.
 *
 * A changed operation clears the outstanding request/token, freshness, cadence
 * and send backoff. An invalid ID stops polling.
 *
 * @param p             Poll state.
 * @param operation_id  Current operation, or @ref IRR_OPERATION_ID_NONE.
 * @param now_us        Current monotonic instant.
 */
void irr_pc_status_poll_track(irr_pc_status_poll_t *p,
                              irr_operation_id_t operation_id,
                              irr_time_us now_us);

/**
 * @brief Stop polling.
 * @param p  Poll state.
 */
void irr_pc_status_poll_stop(irr_pc_status_poll_t *p);

/**
 * @brief Test whether a poll may be sent now.
 *
 * The caller must send any pending actuation/safety command first; this
 * predicate stays true so a command that repeats every tick cannot starve
 * polling.
 *
 * @param p       Poll state.
 * @param now_us  Current monotonic instant.
 * @return        true when a poll is due.
 */
bool irr_pc_status_poll_due(const irr_pc_status_poll_t *p, irr_time_us now_us);

/**
 * @brief Choose the poll slot relative to a pending command.
 *
 * A command that repeats every tick normally keeps priority, but if poll
 * transmission has failed the poll gets one slot before the next command retry.
 *
 * @param p                Poll state.
 * @param now_us           Current monotonic instant.
 * @param command_pending  Whether an actuation command is pending.
 * @return                 Slot choice.
 */
irr_pc_status_poll_slot_t irr_pc_status_poll_slot(
    const irr_pc_status_poll_t *p, irr_time_us now_us, bool command_pending);

/**
 * @brief Record a successfully transmitted poll and its frame token.
 *
 * Cadence is measured from this send.
 *
 * @param p        Poll state.
 * @param session  Frame session token.
 * @param seq      Frame sequence token.
 * @param now_us   Current monotonic instant.
 */
void irr_pc_status_poll_note_sent(irr_pc_status_poll_t *p, uint16_t session,
                                  uint16_t seq, irr_time_us now_us);

/**
 * @brief Record a failed poll transmission and schedule a bounded backoff.
 * @param p       Poll state.
 * @param now_us  Current monotonic instant.
 */
void irr_pc_status_poll_note_send_failed(irr_pc_status_poll_t *p,
                                         irr_time_us now_us);

/**
 * @brief Correlate a PC_STATUS_ACK.
 *
 * Only ACCEPTED updates freshness; mismatched, wrong-token, unsolicited and
 * timed-out responses leave freshness untouched.
 *
 * @param p             Poll state.
 * @param operation_id  Operation named by the response.
 * @param session       Response session token.
 * @param seq           Response sequence token.
 * @param now_us        Current monotonic instant.
 * @return              Correlation result.
 */
irr_pc_status_rx_t irr_pc_status_poll_note_status(
    irr_pc_status_poll_t *p, irr_operation_id_t operation_id, uint16_t session,
    uint16_t seq, irr_time_us now_us);

/**
 * @brief Test whether a fresh accepted response exists for the operation.
 * @param p          Poll state.
 * @param now_us     Current monotonic instant.
 * @param max_age_us Maximum acceptable response age.
 * @return           true when a sufficiently fresh response exists.
 */
bool irr_pc_status_poll_fresh(const irr_pc_status_poll_t *p, irr_time_us now_us,
                              irr_time_us max_age_us);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_PC_STATUS_POLL_H */
