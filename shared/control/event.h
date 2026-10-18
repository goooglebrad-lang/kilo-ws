#ifndef IRR_SHARED_CONTROL_EVENT_H
#define IRR_SHARED_CONTROL_EVENT_H

/*
 * Event and command contract for the portable controller core.
 *
 * Core controller functions consume timestamped events and produce bounded
 * commands plus a next deadline. Events are ordered by
 * (time_us, priority, device_id, seq) where a lower priority value is earlier
 * and seq is a monotonically increasing insertion counter that makes equal
 * timestamps fully deterministic.
 */

#include <stdint.h>

#include "shared/control/time.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    IRR_EVENT_NONE = 0,
    IRR_EVENT_TIMER,      /* controller deadline fired */
    IRR_EVENT_COMMAND,    /* external command from UI/other device */
    IRR_EVENT_SENSOR,     /* sensor sample delivered */
    IRR_EVENT_POWER,      /* power state / fault change */
    IRR_EVENT_HAL_DONE,   /* asynchronous HAL operation completed */
    IRR_EVENT_FAULT,      /* fault injected or reported */
    IRR_EVENT_ASSERT      /* scenario assertion checkpoint */
} irr_event_type_t;

/* Priority: lower value is processed earlier at equal time. */
#define IRR_PRIORITY_POWER   0
#define IRR_PRIORITY_PHYSICAL 1
#define IRR_PRIORITY_DELIVERY 2
#define IRR_PRIORITY_CONTROL  3
#define IRR_PRIORITY_ASSERT   4

typedef struct {
    irr_time_us time;      /* virtual monotonic time the event is due */
    uint8_t priority;      /* tie-break, lower first */
    uint32_t device_id;    /* owning device/context */
    uint64_t seq;          /* insertion sequence, assigned by the engine */
    irr_event_type_t type;
    uint32_t data;         /* opaque payload (command id, sensor id, ...) */
} irr_event_t;

/* Deterministic total order over events (see header comment). */
int irr_event_compare(const irr_event_t *a, const irr_event_t *b);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_CONTROL_EVENT_H */
