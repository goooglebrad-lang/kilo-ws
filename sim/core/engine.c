/**
 * @file engine.c
 * @brief Implementation of the deterministic single-thread event engine (see engine.h).
 * @req SIM-T-005
 */

#include "sim/core/engine.h"

/**
 * @brief Initialise an engine to an empty first generation.
 */
void irr_engine_init(irr_engine_t *e)
{
    e->size = 0;
    e->generation = 1;
    e->next_seq = 0;
    e->now = 0;
    e->last_event_time = IRR_TIME_NEVER;
    e->zero_time_count = 0;
    e->zero_time_budget = IRR_ENGINE_DEFAULT_ZERO_TIME_BUDGET;
    e->paused = false;
    e->trace_size = 0;
}

/**
 * @brief Start a new boot generation: clears queued events, resets virtual time and trace.
 */
void irr_engine_reset(irr_engine_t *e)
{
    e->size = 0;
    e->generation++;
    e->now = 0;
    e->last_event_time = IRR_TIME_NEVER;
    e->zero_time_count = 0;
    e->paused = false;
    e->trace_size = 0;
}

/**
 * @brief Set the zero-time budget.
 */
void irr_engine_set_zero_time_budget(irr_engine_t *e, uint32_t budget)
{
    e->zero_time_budget = budget;
}

/** @brief Insert an event keeping the array sorted by @ref irr_event_compare. */
static irr_engine_status_t engine_insert(irr_engine_t *e, const irr_event_t *ev)
{
    if (e->size >= IRR_ENGINE_MAX_EVENTS) {
        return IRR_ENGINE_FULL;
    }

    size_t i = e->size;
    while (i > 0 && irr_event_compare(ev, &e->events[i - 1]) < 0) {
        e->events[i] = e->events[i - 1];
        i--;
    }
    e->events[i] = *ev;
    e->size++;
    return IRR_ENGINE_OK;
}

/** @brief Append one consumed event to the bounded canonical trace. */
static void engine_record_trace(irr_engine_t *e, const irr_event_t *ev)
{
    if (e->trace_size >= IRR_ENGINE_MAX_TRACE) {
        return;
    }
    e->trace[e->trace_size].time = ev->time;
    e->trace[e->trace_size].type = ev->type;
    e->trace[e->trace_size].device_id = ev->device_id;
    e->trace[e->trace_size].data = ev->data;
    e->trace_size++;
}

/**
 * @brief Insert an event (seq is assigned here) and return a generation-tagged handle.
 */
irr_engine_status_t irr_engine_schedule(irr_engine_t *e, const irr_event_t *ev,
                                        irr_event_handle_t *handle)
{
    irr_event_t copy = *ev;
    copy.seq = e->next_seq++;

    irr_engine_status_t status = engine_insert(e, &copy);
    if (status != IRR_ENGINE_OK) {
        return status;
    }

    if (handle != NULL) {
        handle->generation = e->generation;
        handle->seq = copy.seq;
    }
    return IRR_ENGINE_OK;
}

/**
 * @brief Consume the next event in total order; advances virtual time to it.
 *             @ref IRR_ENGINE_ZERO_TIME_LOOP.
 */
irr_engine_status_t irr_engine_advance(irr_engine_t *e, irr_event_t *out)
{
    if (e->size == 0) {
        return IRR_ENGINE_EMPTY;
    }

    *out = e->events[0];

    /* Shift remaining events left. */
    for (size_t i = 1; i < e->size; i++) {
        e->events[i - 1] = e->events[i];
    }
    e->size--;

    /* Zero-time loop bound. */
    if (out->time == e->last_event_time) {
        e->zero_time_count++;
    } else {
        e->zero_time_count = 1;
        e->last_event_time = out->time;
    }

    e->now = out->time;
    engine_record_trace(e, out);

    if (e->zero_time_count > e->zero_time_budget) {
        return IRR_ENGINE_ZERO_TIME_LOOP;
    }
    return IRR_ENGINE_OK;
}

/**
 * @brief Test whether a handle belongs to the current generation.
 */
bool irr_engine_handle_valid(const irr_engine_t *e, irr_event_handle_t h)
{
    return h.generation == e->generation;
}

/**
 * @brief Current virtual monotonic time.
 */
irr_time_us irr_engine_now(const irr_engine_t *e)
{
    return e->now;
}

/**
 * @brief Current engine generation.
 */
uint64_t irr_engine_generation(const irr_engine_t *e)
{
    return e->generation;
}

/**
 * @brief Number of queued (pending) events.
 */
size_t irr_engine_pending(const irr_engine_t *e)
{
    return e->size;
}

/**
 * @brief Pause wall-clock pacing (never moves or freezes virtual time).
 */
void irr_engine_pause(irr_engine_t *e)
{
    e->paused = true;
}

/**
 * @brief Resume wall-clock pacing.
 */
void irr_engine_resume(irr_engine_t *e)
{
    e->paused = false;
}

/**
 * @brief Test whether the engine is paused.
 */
bool irr_engine_paused(const irr_engine_t *e)
{
    return e->paused;
}

/**
 * @brief Number of recorded trace entries.
 */
size_t irr_engine_trace_count(const irr_engine_t *e)
{
    return e->trace_size;
}

/**
 * @brief Borrow the canonical trace array (engine-owned; do not free).
 */
const irr_trace_entry_t *irr_engine_trace(const irr_engine_t *e)
{
    return e->trace;
}

/**
 * @brief Compare two engines' traces for determinism.
 */
bool irr_engine_trace_equal(const irr_engine_t *a, const irr_engine_t *b)
{
    if (a->trace_size != b->trace_size) {
        return false;
    }
    for (size_t i = 0; i < a->trace_size; i++) {
        if (a->trace[i].time != b->trace[i].time ||
            a->trace[i].type != b->trace[i].type ||
            a->trace[i].device_id != b->trace[i].device_id ||
            a->trace[i].data != b->trace[i].data) {
            return false;
        }
    }
    return true;
}
