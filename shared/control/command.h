#ifndef IRR_SHARED_CONTROL_COMMAND_H
#define IRR_SHARED_CONTROL_COMMAND_H

/**
 * @file command.h
 * @brief Bounded command-output contract.
 *
 * @req SYS-T-013
 *
 * Core handlers never actuate hardware directly; they emit bounded commands
 * into a fixed-capacity queue that an adapter drains. The queue is a fixed
 * ring buffer with no allocation, so it is safe on the small MCUs and in the
 * deterministic runner alike.
 */

#include <stdint.h>
#include <stdbool.h>

#include "shared/control/time.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Command kinds emitted by the controller core. */
typedef enum {
    IRR_CMD_NONE = 0,     /**< No command. */
    IRR_CMD_SET_OUTPUT,   /**< Enable/disable an actuator output. */
    IRR_CMD_RENEW_LEASE,  /**< Extend an actuator permit. */
    IRR_CMD_STOP          /**< Terminal stop for an operation. */
} irr_command_kind_t;

/** @brief One bounded actuator command. */
typedef struct {
    irr_command_kind_t kind; /**< Command kind. */
    uint32_t device_id;      /**< Target device/context. */
    uint32_t target;         /**< Outlet / valve / rail selector. */
    uint32_t value;          /**< 0 = off, nonzero = on or level. */
    irr_time_us deadline;    /**< Permit expiry for this command. */
} irr_command_t;

/** @brief Fixed queue capacity (no allocation; a full queue rejects pushes). */
#define IRR_COMMAND_QUEUE_CAPACITY 8

/** @brief Fixed-capacity ring buffer of commands. */
typedef struct {
    irr_command_t items[IRR_COMMAND_QUEUE_CAPACITY]; /**< Backing storage. */
    uint8_t head;                                    /**< Oldest item index. */
    uint8_t count;                                   /**< Item count. */
} irr_command_queue_t;

/**
 * @brief Initialise an empty command queue.
 * @param q  Queue to initialise.
 */
void irr_command_queue_init(irr_command_queue_t *q);

/**
 * @brief Push a command onto the queue.
 * @param q    Queue.
 * @param cmd  Command to copy in.
 * @return     false when the queue is full (bounded output).
 */
bool irr_command_queue_push(irr_command_queue_t *q, const irr_command_t *cmd);

/**
 * @brief Pop the oldest command.
 * @param q    Queue.
 * @param out  Receives the command.
 * @return     false when the queue is empty.
 */
bool irr_command_queue_pop(irr_command_queue_t *q, irr_command_t *out);

/**
 * @brief Number of queued commands.
 * @param q  Queue.
 * @return   Item count.
 */
uint8_t irr_command_queue_count(const irr_command_queue_t *q);

/**
 * @brief Test whether the queue is full.
 * @param q  Queue.
 * @return   true when no further push can succeed.
 */
bool irr_command_queue_full(const irr_command_queue_t *q);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_CONTROL_COMMAND_H */
