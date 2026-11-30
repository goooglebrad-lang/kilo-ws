#ifndef IRR_SHARED_COMM_BUS_SERVICE_H
#define IRR_SHARED_COMM_BUS_SERVICE_H

/**
 * @file bus_service.h
 * @brief Portable master-side bus service: one outstanding unicast transaction
 *        with explicit class priority, bounded waits and pre-transmission send
 *        retries, response turnaround, and exact
 *        destination/source/session/sequence/type correlation.
 *
 * @req COM-T-009
 *
 * SAFETY requests cancel an outstanding lower-class transaction and all older
 * queued CONTROL/POLL requests. The service refuses such a cancellation unless
 * a cancellation notifier is installed, so a caller cannot silently lose
 * work. Requests submitted after the safety request remain queued and may run
 * only after the safety transaction is complete.
 *
 * When SAFETY preempts a transaction that was awaiting a response, the full
 * remaining old response window plus one turnaround is reserved before safety
 * transmission. This primitive does not consume a transport remote-idle proof;
 * callers must not assume the window can be skipped.
 *
 * Requests are copied into a fixed queue; no allocation is performed. Ordinary
 * submissions never evict queued work: a full queue is reported as FULL.
 *
 * No protocol retry is performed: a response timeout is terminal, because the
 * current node protocol does not provide confirmed session/sequence replay
 * suppression. Only failures that provably accepted zero bytes may be retried,
 * within a bounded count and bounded send deadline. A partial transmit is
 * terminal and reported as SEND_UNCERTAIN, never as a rejected send.
 * If an uncertain transmit cannot be observed settling within the bounded
 * send deadline, the service latches BUS_FAULT and rejects new submissions.
 *
 * Buffered receive frames are correlated before a response timeout is
 * evaluated. Partial RX may delay the timeout only for a bounded grace period;
 * after that the partial frame is discarded and the transaction times out.
 * A frame that arrives after a timeout has already been processed is reported
 * as unsolicited or mismatched.
 *
 * Response deadlines and the post-transmit turnaround start from the observed
 * TX-complete transition (the byte-link becoming idle), not from enqueue.
 *
 * The service only transmits after the byte-link reports idle. A transport
 * whose local `idle` cannot observe a remote transmitter must not report idle
 * during that gap; that remains a transport/driver obligation.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "shared/comm/master_runtime.h"
#include "shared/comm/message.h"
#include "shared/control/time.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Fixed request queue depth. */
#define IRR_BUS_SERVICE_QUEUE_DEPTH 8u
/** @brief Hard cap on pre-transmission send retries. */
#define IRR_BUS_SERVICE_MAX_SEND_RETRY_LIMIT 3u
/** Shared one-byte receive-attempt cap for one service step. */
#define IRR_BUS_SERVICE_RX_BUDGET IRR_MASTER_RX_BUDGET
/** @brief Maximum bounded wait (60 seconds). */
#define IRR_BUS_SERVICE_MAX_WAIT_US 60000000
/** @brief Default response timeout. */
#define IRR_BUS_SERVICE_DEFAULT_RESPONSE_TIMEOUT_US 500000
/** @brief Default send timeout. */
#define IRR_BUS_SERVICE_DEFAULT_SEND_TIMEOUT_US 500000
/** @brief Default post-transmit turnaround. */
#define IRR_BUS_SERVICE_DEFAULT_TURNAROUND_US 1000
/** @brief Default backoff between send attempts. */
#define IRR_BUS_SERVICE_DEFAULT_SEND_BACKOFF_US 1000
/** @brief Default partial-RX grace period. */
#define IRR_BUS_SERVICE_DEFAULT_RX_GRACE_US 1000
/** @brief Default send-retry limit. */
#define IRR_BUS_SERVICE_DEFAULT_SEND_RETRY_LIMIT 2u

/** @brief Request priority class (a lower value preempts). */
typedef enum {
    IRR_BUS_CLASS_SAFETY = 0,  /**< Safety traffic; preempts lower classes. */
    IRR_BUS_CLASS_CONTROL = 1, /**< Actuation control traffic. */
    IRR_BUS_CLASS_POLL = 2     /**< Status polling traffic. */
} irr_bus_class_t;

/** @brief Request submission result. */
typedef enum {
    IRR_BUS_SUBMIT_OK = 0,        /**< Request queued. */
    IRR_BUS_SUBMIT_INVALID = 1,   /**< Invalid request. */
    IRR_BUS_SUBMIT_FULL = 2,      /**< Queue is full. */
    IRR_BUS_SUBMIT_NO_NOTIFIER = 3, /**< Safety preemption has no notifier. */
    IRR_BUS_SUBMIT_FAULT = 4      /**< Service latched a bus fault. */
} irr_bus_submit_result_t;

/** @brief Completion event kind. */
typedef enum {
    IRR_BUS_EVENT_NONE = 0,          /**< No event. */
    IRR_BUS_EVENT_COMPLETE = 1,      /**< Transaction completed. */
    IRR_BUS_EVENT_TIMEOUT = 2,       /**< Response timeout. */
    IRR_BUS_EVENT_SEND_FAILED = 3,   /**< Provably not transmitted. */
    IRR_BUS_EVENT_SEND_UNCERTAIN = 4,/**< Partial or unobserved completion. */
    IRR_BUS_EVENT_CANCELLED = 5,     /**< Cancelled by preemption. */
    IRR_BUS_EVENT_BUS_FAULT = 6      /**< Bus fault latched. */
} irr_bus_event_t;

/** @brief Why a transaction was cancelled. */
typedef enum {
    IRR_BUS_CANCEL_NONE = 0,       /**< Not cancelled. */
    IRR_BUS_CANCEL_PREEMPTED = 1,  /**< Preempted by a higher class. */
    IRR_BUS_CANCEL_SAFETY_PURGE = 2, /**< Purged by a safety request. */
    IRR_BUS_CANCEL_BUS_FAULT = 3   /**< Bus fault. */
} irr_bus_cancel_reason_t;

/** @brief Latched bus-fault cause. */
typedef enum {
    IRR_BUS_FAULT_NONE = 0,            /**< No fault. */
    IRR_BUS_FAULT_TX_SETTLE_TIMEOUT = 1, /**< TX never observed settling. */
    IRR_BUS_FAULT_TOKEN_UNAVAILABLE = 2, /**< No fresh sequence/session; no TX. */
    IRR_BUS_FAULT_RX_CONTRACT = 3 /**< Driver reported an invalid RX count. */
} irr_bus_fault_reason_t;

/** @brief Transaction state machine states. */
typedef enum {
    IRR_BUS_TXN_IDLE = 0,          /**< No active transaction. */
    IRR_BUS_TXN_WAIT_SEND = 1,     /**< Waiting for the next send attempt. */
    IRR_BUS_TXN_WAIT_TX_COMPLETE = 2, /**< Waiting for TX to settle. */
    IRR_BUS_TXN_WAIT_RESPONSE = 3  /**< Waiting for a response. */
} irr_bus_txn_state_t;

/** @brief Bus service timing and retry configuration. */
typedef struct {
    irr_time_us response_timeout_us; /**< Response timeout. */
    irr_time_us send_timeout_us;     /**< Send settle timeout. */
    irr_time_us turnaround_us;       /**< Post-transmit turnaround. */
    irr_time_us send_backoff_us;     /**< Backoff between send attempts. */
    irr_time_us rx_grace_us;         /**< Partial-RX grace period. */
    uint32_t send_retry_limit;       /**< Maximum send retries. */
} irr_bus_service_config_t;

/** @brief One queued bus request. */
typedef struct {
    irr_bus_class_t cls;         /**< Priority class. */
    irr_link_addr_t dst;         /**< Destination address. */
    irr_msg_t msg;               /**< Request message. */
    irr_msg_type_t expected_type;/**< Expected response type. */
    uint32_t tag;                /**< Caller correlation tag. */
    bool match_operation;       /**< Require status operation identity. */
    uint64_t operation_id;      /**< Expected STATUS/PC_STATUS operation. */
    irr_time_us queued_deadline_us; /**< Optional finite send-by instant; 0 disables. */
} irr_bus_request_t;

/** @brief Completed transaction report. */
typedef struct {
    irr_bus_event_t event;             /**< Completion event. */
    irr_bus_cancel_reason_t cancel_reason; /**< Cancellation reason. */
    irr_bus_fault_reason_t fault_reason;   /**< Fault reason. */
    irr_bus_class_t cls;               /**< Request class. */
    irr_link_addr_t dst;               /**< Destination address. */
    irr_msg_type_t request_type;       /**< Request message type. */
    irr_msg_type_t expected_type;      /**< Expected response type. */
    uint16_t session;                  /**< Request session token. */
    uint16_t seq;                      /**< Request sequence token. */
    uint32_t attempts;                 /**< Send attempts made. */
    uint32_t tag;                      /**< Caller correlation tag. */
    bool has_response;                 /**< A response is present. */
    irr_msg_t response;                /**< Accepted response. */
} irr_bus_completion_t;

/**
 * @brief Cancellation notifier callback.
 * @param ctx         Caller context.
 * @param completion  Description of the cancelled transaction.
 */
typedef void (*irr_bus_cancel_fn)(void *ctx,
                                  const irr_bus_completion_t *completion);

/** @brief The single in-flight transaction. */
typedef struct {
    irr_bus_request_t request;    /**< Active request. */
    irr_bus_txn_state_t state;    /**< Transaction state. */
    uint16_t token_session;       /**< Assigned session token. */
    uint16_t token_seq;           /**< Assigned sequence token. */
    bool token_valid;             /**< A token is assigned. */
    bool tx_in_flight;            /**< Transmit is in flight. */
    irr_time_us next_send_us;     /**< Earliest next send attempt. */
    irr_time_us wait_deadline_us; /**< Response deadline. */
    irr_time_us tx_complete_us;   /**< Observed TX-complete instant. */
    irr_time_us grace_deadline_us;/**< Partial-RX grace deadline. */
    uint32_t attempts;            /**< Send attempts made. */
    uint32_t send_failures;       /**< Failed send attempts. */
} irr_bus_active_t;

/** @brief Bus service state. */
typedef struct {
    irr_master_t *master;            /**< Master runtime. */
    irr_bus_service_config_t config; /**< Timing/retry configuration. */
    irr_bus_cancel_fn on_cancel;     /**< Cancellation notifier. */
    void *on_cancel_ctx;             /**< Notifier context. */

    irr_bus_request_t queue[IRR_BUS_SERVICE_QUEUE_DEPTH]; /**< Request queue. */
    uint8_t queue_count;             /**< Queued requests. */

    irr_bus_active_t active;         /**< Active transaction. */
    irr_time_us not_before_us;       /**< Earliest next activity. */
    irr_time_us quiet_until_us;      /**< Bus quiet window end. */
    irr_time_us tx_settle_deadline_us; /**< TX-settle deadline. */
    bool tx_settle_pending;          /**< Waiting for TX to settle. */
    bool preempt_response_after_tx;  /**< Preserve preempted response window. */
    bool fault_latched;              /**< Bus fault latched. */
    irr_bus_fault_reason_t fault_reason; /**< Fault cause. */

    uint32_t submitted;              /**< Requests submitted. */
    uint32_t completed;              /**< Transactions completed. */
    uint32_t timeouts;               /**< Response timeouts. */
    uint32_t send_failures;          /**< Send failures. */
    uint32_t send_timeouts;          /**< Send-settle timeouts. */
    uint32_t responses_accepted;     /**< Responses accepted. */
    uint32_t responses_rejected;     /**< Responses rejected. */
    uint32_t responses_wrong_destination; /**< Wrong-address responses. */
    uint32_t responses_wrong_source; /**< Wrong-source responses. */
    uint32_t responses_wrong_token;  /**< Wrong-token responses. */
    uint32_t responses_wrong_type;   /**< Wrong-type responses. */
    uint32_t responses_wrong_operation; /**< Wrong command or operation. */
    uint32_t responses_early;        /**< Early responses. */
    uint32_t responses_unsolicited;  /**< Unsolicited responses. */
    uint32_t preempted;              /**< Preempted transactions. */
    uint32_t purged;                 /**< Purged queued requests. */
} irr_bus_service_t;

/**
 * @brief Test whether a priority class is defined.
 * @param cls  Class.
 * @return     true when defined.
 */
bool irr_bus_class_valid(irr_bus_class_t cls);

/**
 * @brief Fill a configuration with the documented defaults.
 * @param cfg  Configuration.
 */
void irr_bus_service_config_default(irr_bus_service_config_t *cfg);

/**
 * @brief Initialise a bus service.
 * @param service  Service state.
 * @param master   Master runtime.
 * @param cfg      Configuration, or NULL for defaults.
 */
void irr_bus_service_init(irr_bus_service_t *service, irr_master_t *master,
                          const irr_bus_service_config_t *cfg);

/**
 * @brief Install the cancellation notifier.
 *
 * Without one, a SAFETY request that would cancel active or queued work fails
 * closed with NO_NOTIFIER and changes no state.
 *
 * @param service  Service state.
 * @param fn       Notifier callback, or NULL to clear.
 * @param ctx      Context passed to @p fn.
 */
void irr_bus_service_set_cancel_notifier(irr_bus_service_t *service,
                                         irr_bus_cancel_fn fn, void *ctx);

/**
 * @brief Submit a request.
 * @param service  Service state.
 * @param request  Request.
 * @return         Submission result.
 */
irr_bus_submit_result_t irr_bus_service_submit(irr_bus_service_t *service,
                                               const irr_bus_request_t *request);

/**
 * @brief Advance RX, timeout and transmit state.
 *
 * Buffered RX is processed first. Returns at most one completion per call;
 * @p out is filled when an event is returned.
 *
 * @param service  Service state.
 * @param now_us   Current monotonic instant.
 * @param out      Receives the completion.
 * @return         Completion event, or @ref IRR_BUS_EVENT_NONE.
 */
irr_bus_event_t irr_bus_service_step(irr_bus_service_t *service,
                                     irr_time_us now_us,
                                     irr_bus_completion_t *out);

/**
 * @brief Test whether no transaction is active and the queue is empty.
 * @param service  Service state.
 * @return         true when idle.
 */
bool irr_bus_service_idle(const irr_bus_service_t *service);

/**
 * @brief Number of queued requests.
 * @param service  Service state.
 * @return         Queued request count.
 */
uint8_t irr_bus_service_queued(const irr_bus_service_t *service);

/**
 * @brief Test whether a bus fault is latched.
 * @param service  Service state.
 * @return         true when faulted.
 */
bool irr_bus_service_faulted(const irr_bus_service_t *service);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_BUS_SERVICE_H */
