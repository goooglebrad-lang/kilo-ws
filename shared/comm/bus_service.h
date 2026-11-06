#ifndef IRR_SHARED_COMM_BUS_SERVICE_H
#define IRR_SHARED_COMM_BUS_SERVICE_H

/*
 * Portable master-side bus service: one outstanding unicast transaction with
 * explicit class priority, bounded waits and pre-transmission send retries,
 * response turnaround, and exact destination/source/session/sequence/type
 * correlation.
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

#define IRR_BUS_SERVICE_QUEUE_DEPTH 8u
#define IRR_BUS_SERVICE_MAX_SEND_RETRY_LIMIT 3u
#define IRR_BUS_SERVICE_MAX_WAIT_US 60000000
#define IRR_BUS_SERVICE_DEFAULT_RESPONSE_TIMEOUT_US 500000
#define IRR_BUS_SERVICE_DEFAULT_SEND_TIMEOUT_US 500000
#define IRR_BUS_SERVICE_DEFAULT_TURNAROUND_US 1000
#define IRR_BUS_SERVICE_DEFAULT_SEND_BACKOFF_US 1000
#define IRR_BUS_SERVICE_DEFAULT_RX_GRACE_US 1000
#define IRR_BUS_SERVICE_DEFAULT_SEND_RETRY_LIMIT 2u

typedef enum {
    IRR_BUS_CLASS_SAFETY = 0,
    IRR_BUS_CLASS_CONTROL = 1,
    IRR_BUS_CLASS_POLL = 2
} irr_bus_class_t;

typedef enum {
    IRR_BUS_SUBMIT_OK = 0,
    IRR_BUS_SUBMIT_INVALID = 1,
    IRR_BUS_SUBMIT_FULL = 2,
    IRR_BUS_SUBMIT_NO_NOTIFIER = 3,
    IRR_BUS_SUBMIT_FAULT = 4
} irr_bus_submit_result_t;

typedef enum {
    IRR_BUS_EVENT_NONE = 0,
    IRR_BUS_EVENT_COMPLETE = 1,
    IRR_BUS_EVENT_TIMEOUT = 2,
    IRR_BUS_EVENT_SEND_FAILED = 3,    /* provably not transmitted */
    IRR_BUS_EVENT_SEND_UNCERTAIN = 4, /* partial or unobserved completion */
    IRR_BUS_EVENT_CANCELLED = 5,
    IRR_BUS_EVENT_BUS_FAULT = 6
} irr_bus_event_t;

typedef enum {
    IRR_BUS_CANCEL_NONE = 0,
    IRR_BUS_CANCEL_PREEMPTED = 1,
    IRR_BUS_CANCEL_SAFETY_PURGE = 2,
    IRR_BUS_CANCEL_BUS_FAULT = 3
} irr_bus_cancel_reason_t;

typedef enum {
    IRR_BUS_FAULT_NONE = 0,
    IRR_BUS_FAULT_TX_SETTLE_TIMEOUT = 1
} irr_bus_fault_reason_t;

typedef enum {
    IRR_BUS_TXN_IDLE = 0,
    IRR_BUS_TXN_WAIT_SEND = 1,
    IRR_BUS_TXN_WAIT_TX_COMPLETE = 2,
    IRR_BUS_TXN_WAIT_RESPONSE = 3
} irr_bus_txn_state_t;

typedef struct {
    irr_time_us response_timeout_us;
    irr_time_us send_timeout_us;
    irr_time_us turnaround_us;
    irr_time_us send_backoff_us;
    irr_time_us rx_grace_us;
    uint32_t send_retry_limit;
} irr_bus_service_config_t;

typedef struct {
    irr_bus_class_t cls;
    irr_link_addr_t dst;
    irr_msg_t msg;
    irr_msg_type_t expected_type;
    uint32_t tag;
} irr_bus_request_t;

typedef struct {
    irr_bus_event_t event;
    irr_bus_cancel_reason_t cancel_reason;
    irr_bus_fault_reason_t fault_reason;
    irr_bus_class_t cls;
    irr_link_addr_t dst;
    irr_msg_type_t request_type;
    irr_msg_type_t expected_type;
    uint16_t session;
    uint16_t seq;
    uint32_t attempts;
    uint32_t tag;
    bool has_response;
    irr_msg_t response;
} irr_bus_completion_t;

typedef void (*irr_bus_cancel_fn)(void *ctx,
                                  const irr_bus_completion_t *completion);

typedef struct {
    irr_bus_request_t request;
    irr_bus_txn_state_t state;
    uint16_t token_session;
    uint16_t token_seq;
    bool token_valid;
    bool tx_in_flight;
    irr_time_us next_send_us;
    irr_time_us wait_deadline_us;
    irr_time_us tx_complete_us;
    irr_time_us grace_deadline_us;
    uint32_t attempts;
    uint32_t send_failures;
} irr_bus_active_t;

typedef struct {
    irr_master_t *master;
    irr_bus_service_config_t config;
    irr_bus_cancel_fn on_cancel;
    void *on_cancel_ctx;

    irr_bus_request_t queue[IRR_BUS_SERVICE_QUEUE_DEPTH];
    uint8_t queue_count;

    irr_bus_active_t active;
    irr_time_us not_before_us;
    irr_time_us quiet_until_us;
    irr_time_us tx_settle_deadline_us;
    bool tx_settle_pending;
    bool preempt_response_after_tx;
    bool fault_latched;
    irr_bus_fault_reason_t fault_reason;

    uint32_t submitted;
    uint32_t completed;
    uint32_t timeouts;
    uint32_t send_failures;
    uint32_t send_timeouts;
    uint32_t responses_accepted;
    uint32_t responses_rejected;
    uint32_t responses_wrong_destination;
    uint32_t responses_wrong_source;
    uint32_t responses_wrong_token;
    uint32_t responses_wrong_type;
    uint32_t responses_early;
    uint32_t responses_unsolicited;
    uint32_t preempted;
    uint32_t purged;
} irr_bus_service_t;

bool irr_bus_class_valid(irr_bus_class_t cls);

void irr_bus_service_config_default(irr_bus_service_config_t *cfg);

void irr_bus_service_init(irr_bus_service_t *service, irr_master_t *master,
                          const irr_bus_service_config_t *cfg);

/* Install the cancellation notifier. Without one, a SAFETY request that would
 * cancel active or queued work fails closed with NO_NOTIFIER and changes no
 * state. */
void irr_bus_service_set_cancel_notifier(irr_bus_service_t *service,
                                         irr_bus_cancel_fn fn, void *ctx);

irr_bus_submit_result_t irr_bus_service_submit(irr_bus_service_t *service,
                                               const irr_bus_request_t *request);

/* Advance RX, timeout and transmit state. Buffered RX is processed first.
 * Returns at most one completion per call; `out` is filled when an event is
 * returned. */
irr_bus_event_t irr_bus_service_step(irr_bus_service_t *service,
                                     irr_time_us now_us,
                                     irr_bus_completion_t *out);

bool irr_bus_service_idle(const irr_bus_service_t *service);
uint8_t irr_bus_service_queued(const irr_bus_service_t *service);
bool irr_bus_service_faulted(const irr_bus_service_t *service);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_BUS_SERVICE_H */
