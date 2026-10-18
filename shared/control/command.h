#ifndef IRR_SHARED_CONTROL_COMMAND_H
#define IRR_SHARED_CONTROL_COMMAND_H

/*
 * Bounded command-output contract.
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

typedef enum {
    IRR_CMD_NONE = 0,
    IRR_CMD_SET_OUTPUT,   /* enable/disable an actuator output */
    IRR_CMD_RENEW_LEASE,  /* extend an actuator permit */
    IRR_CMD_STOP          /* terminal stop for an operation */
} irr_command_kind_t;

typedef struct {
    irr_command_kind_t kind;
    uint32_t device_id;   /* target device/context */
    uint32_t target;      /* outlet / valve / rail selector */
    uint32_t value;       /* 0 = off, nonzero = on or level */
    irr_time_us deadline; /* permit expiry for this command */
} irr_command_t;

#define IRR_COMMAND_QUEUE_CAPACITY 8

typedef struct {
    irr_command_t items[IRR_COMMAND_QUEUE_CAPACITY];
    uint8_t head;
    uint8_t count;
} irr_command_queue_t;

void irr_command_queue_init(irr_command_queue_t *q);

/* Push a command; returns false when the queue is full (bounded output). */
bool irr_command_queue_push(irr_command_queue_t *q, const irr_command_t *cmd);

/* Pop the oldest command; returns false when empty. */
bool irr_command_queue_pop(irr_command_queue_t *q, irr_command_t *out);

uint8_t irr_command_queue_count(const irr_command_queue_t *q);
bool irr_command_queue_full(const irr_command_queue_t *q);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_CONTROL_COMMAND_H */
