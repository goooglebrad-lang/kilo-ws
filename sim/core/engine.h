#ifndef IRR_SIM_CORE_ENGINE_H
#define IRR_SIM_CORE_ENGINE_H

/*
 * Deterministic single-thread event engine.
 *
 * The engine owns a virtual monotonic clock and a bounded, totally-ordered
 * event queue. Virtual time advances only when an event is consumed; pause and
 * pacing affect wall-clock behaviour only and never move virtual time. Resets
 * create a new generation, which invalidates any pending callbacks/events from
 * the previous generation. A bounded zero-time budget rejects non-progressing
 * event loops at a single timestamp.
 */

#include <stddef.h>
#include <stdbool.h>

#include "shared/control/event.h"
#include "shared/control/time.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IRR_ENGINE_MAX_EVENTS 64
#define IRR_ENGINE_MAX_TRACE 256
#define IRR_ENGINE_DEFAULT_ZERO_TIME_BUDGET 32

typedef enum {
    IRR_ENGINE_OK = 0,
    IRR_ENGINE_EMPTY = 1,
    IRR_ENGINE_FULL = 2,
    IRR_ENGINE_ZERO_TIME_LOOP = 3,
    IRR_ENGINE_STALE = 4
} irr_engine_status_t;

/* Handle to a scheduled event, valid only within its generation. */
typedef struct {
    uint64_t generation;
    uint64_t seq;
} irr_event_handle_t;

typedef struct {
    irr_time_us time;
    irr_event_type_t type;
    uint32_t device_id;
    uint32_t data;
} irr_trace_entry_t;

typedef struct {
    irr_event_t events[IRR_ENGINE_MAX_EVENTS];
    size_t size;

    uint64_t generation;
    uint64_t next_seq;

    irr_time_us now;
    irr_time_us last_event_time;
    uint32_t zero_time_count;
    uint32_t zero_time_budget;

    bool paused;

    irr_trace_entry_t trace[IRR_ENGINE_MAX_TRACE];
    size_t trace_size;
} irr_engine_t;

void irr_engine_init(irr_engine_t *e);

/* New boot generation: clears queued events, resets virtual time and trace. */
void irr_engine_reset(irr_engine_t *e);

void irr_engine_set_zero_time_budget(irr_engine_t *e, uint32_t budget);

/* Insert an event (seq is assigned here). Returns a generation-tagged handle. */
irr_engine_status_t irr_engine_schedule(irr_engine_t *e, const irr_event_t *ev,
                                        irr_event_handle_t *handle);

/* Consume the next event in total order; advances virtual time to it. */
irr_engine_status_t irr_engine_advance(irr_engine_t *e, irr_event_t *out);

/* True when the handle belongs to the current generation. */
bool irr_engine_handle_valid(const irr_engine_t *e, irr_event_handle_t h);

irr_time_us irr_engine_now(const irr_engine_t *e);
uint64_t irr_engine_generation(const irr_engine_t *e);
size_t irr_engine_pending(const irr_engine_t *e);

void irr_engine_pause(irr_engine_t *e);
void irr_engine_resume(irr_engine_t *e);
bool irr_engine_paused(const irr_engine_t *e);

size_t irr_engine_trace_count(const irr_engine_t *e);
const irr_trace_entry_t *irr_engine_trace(const irr_engine_t *e);
bool irr_engine_trace_equal(const irr_engine_t *a, const irr_engine_t *b);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SIM_CORE_ENGINE_H */
