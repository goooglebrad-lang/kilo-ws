/**
 * @file command.c
 * @brief Implementation of the bounded command-output ring (see command.h).
 *
 * @req SYS-T-013
 */

#include "shared/control/command.h"

/** @brief Initialise an empty command queue. */
void irr_command_queue_init(irr_command_queue_t *q)
{
    q->head = 0;
    q->count = 0;
}

/** @brief Push a command; returns false when the queue is full. */
bool irr_command_queue_push(irr_command_queue_t *q, const irr_command_t *cmd)
{
    if (q->count >= IRR_COMMAND_QUEUE_CAPACITY) {
        return false;
    }
    uint8_t idx = (uint8_t)((q->head + q->count) % IRR_COMMAND_QUEUE_CAPACITY);
    q->items[idx] = *cmd;
    q->count++;
    return true;
}

/** @brief Pop the oldest command; returns false when the queue is empty. */
bool irr_command_queue_pop(irr_command_queue_t *q, irr_command_t *out)
{
    if (q->count == 0) {
        return false;
    }
    *out = q->items[q->head];
    q->head = (uint8_t)((q->head + 1) % IRR_COMMAND_QUEUE_CAPACITY);
    q->count--;
    return true;
}

/** @brief Number of queued commands. */
uint8_t irr_command_queue_count(const irr_command_queue_t *q)
{
    return q->count;
}

/** @brief Test whether no further push can succeed. */
bool irr_command_queue_full(const irr_command_queue_t *q)
{
    return q->count >= IRR_COMMAND_QUEUE_CAPACITY;
}
