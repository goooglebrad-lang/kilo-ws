#ifndef IRR_SIM_CORE_ENGINE_H
#define IRR_SIM_CORE_ENGINE_H

/**
 * @file engine.h
 * @brief Deterministic single-thread event engine.
 *
 * @req SIM-T-005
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

/** @brief Maximum number of queued events (bounded queue capacity). */
#define IRR_ENGINE_MAX_EVENTS 64

/** @brief Maximum number of recorded trace entries. */
#define IRR_ENGINE_MAX_TRACE 256

/** @brief Default number of same-timestamp events allowed before a zero-time loop is reported. */
#define IRR_ENGINE_DEFAULT_ZERO_TIME_BUDGET 32

/** @brief Result codes returned by engine operations. */
typedef enum {
    IRR_ENGINE_OK = 0,             /**< Operation succeeded. */
    IRR_ENGINE_EMPTY = 1,          /**< No event is pending to consume. */
    IRR_ENGINE_FULL = 2,           /**< Event queue is at capacity. */
    IRR_ENGINE_ZERO_TIME_LOOP = 3, /**< Zero-time budget exceeded at one timestamp. */
    IRR_ENGINE_STALE = 4           /**< Stale generation marker for handles from a previous generation. */
} irr_engine_status_t;

/**
 * @brief Handle to a scheduled event, valid only within its generation.
 *
 * @note A reset bumps the engine generation, so any handle from before the
 *       reset is stale and is rejected by @ref irr_engine_handle_valid.
 */
typedef struct {
    uint64_t generation; /**< Engine generation that issued the handle. */
    uint64_t seq;        /**< Insertion sequence assigned at schedule time. */
} irr_event_handle_t;

/**
 * @brief Canonical trace entry recorded for each consumed event.
 *
 * The trace captures the event fields needed to compare runs for determinism.
 */
typedef struct {
    irr_time_us time;         /**< Virtual time at which the event was consumed. */
    irr_event_type_t type;    /**< Event category. */
    uint32_t device_id;       /**< Owning device/context. */
    uint32_t data;            /**< Opaque payload (command id, sensor id, ...). */
} irr_trace_entry_t;

/** @brief Deterministic event engine state. */
typedef struct {
    irr_event_t events[IRR_ENGINE_MAX_EVENTS]; /**< Bounded queue kept in total order. */
    size_t size;                               /**< Number of queued events. */

    uint64_t generation; /**< Current generation; bumped by reset. */
    uint64_t next_seq;   /**< Next insertion sequence to assign. */

    irr_time_us now;              /**< Current virtual monotonic time. */
    irr_time_us last_event_time;  /**< Timestamp of the last consumed event. */
    uint32_t zero_time_count;     /**< Events consumed so far at the current timestamp. */
    uint32_t zero_time_budget;    /**< Maximum same-timestamp events before a loop is reported. */

    bool paused; /**< When true, wall-clock pacing is paused (virtual time is unchanged). */

    irr_trace_entry_t trace[IRR_ENGINE_MAX_TRACE]; /**< Canonical trace of consumed events. */
    size_t trace_size;                             /**< Number of recorded trace entries. */
} irr_engine_t;

/**
 * @brief Initialise an engine to an empty first generation.
 *
 * @param e  Engine to initialise.
 *
 * @note Sets virtual time to 0, installs
 *       @ref IRR_ENGINE_DEFAULT_ZERO_TIME_BUDGET and clears the queue and trace.
 */
void irr_engine_init(irr_engine_t *e);

/**
 * @brief Start a new boot generation: clears queued events, resets virtual time and trace.
 *
 * @param e  Engine to reset.
 *
 * @note Bumps the generation, so handles issued before the reset become stale.
 */
void irr_engine_reset(irr_engine_t *e);

/**
 * @brief Set the zero-time budget.
 *
 * @param e       Engine to configure.
 * @param budget  Maximum same-timestamp events allowed before
 *                @ref IRR_ENGINE_ZERO_TIME_LOOP is reported.
 */
void irr_engine_set_zero_time_budget(irr_engine_t *e, uint32_t budget);

/**
 * @brief Insert an event (seq is assigned here) and return a generation-tagged handle.
 *
 * @param e       Engine to schedule on.
 * @param ev      Event to copy and insert; its @c seq is replaced by the engine.
 * @param handle  Optional output handle; may be NULL. On success it receives the
 *                current generation and the assigned sequence.
 * @return        @ref IRR_ENGINE_OK on success, @ref IRR_ENGINE_FULL when the
 *                bounded queue is at capacity.
 *
 * @note The event is inserted in deterministic total order (see
 *       @ref irr_event_compare). The queue is bounded; a full queue is reported
 *       as @ref IRR_ENGINE_FULL.
 */
irr_engine_status_t irr_engine_schedule(irr_engine_t *e, const irr_event_t *ev,
                                        irr_event_handle_t *handle);

/**
 * @brief Consume the next event in total order; advances virtual time to it.
 *
 * @param e    Engine to advance.
 * @param out  Receives the consumed event.
 * @return     @ref IRR_ENGINE_OK on success, @ref IRR_ENGINE_EMPTY when no event
 *             is pending, or @ref IRR_ENGINE_ZERO_TIME_LOOP when the zero-time
 *             budget is exceeded at a single timestamp.
 *
 * @note Virtual time advances only here, to the consumed event's time. The
 *       consumed event is also appended to the canonical trace.
 */
irr_engine_status_t irr_engine_advance(irr_engine_t *e, irr_event_t *out);

/**
 * @brief Test whether a handle belongs to the current generation.
 *
 * @param e  Engine to test against.
 * @param h  Handle to check.
 * @return   true when @p h was issued in the engine's current generation.
 */
bool irr_engine_handle_valid(const irr_engine_t *e, irr_event_handle_t h);

/**
 * @brief Current virtual monotonic time.
 *
 * @param e  Engine to query.
 * @return   Virtual time in microseconds.
 */
irr_time_us irr_engine_now(const irr_engine_t *e);

/**
 * @brief Current engine generation.
 *
 * @param e  Engine to query.
 * @return   Generation identifier, bumped by every reset.
 */
uint64_t irr_engine_generation(const irr_engine_t *e);

/**
 * @brief Number of queued (pending) events.
 *
 * @param e  Engine to query.
 * @return   Pending event count.
 */
size_t irr_engine_pending(const irr_engine_t *e);

/**
 * @brief Pause wall-clock pacing.
 *
 * @param e  Engine to pause.
 *
 * @note Pausing affects wall-clock behaviour only; it never moves or freezes
 *       virtual time.
 */
void irr_engine_pause(irr_engine_t *e);

/**
 * @brief Resume wall-clock pacing.
 *
 * @param e  Engine to resume.
 */
void irr_engine_resume(irr_engine_t *e);

/**
 * @brief Test whether the engine is paused.
 *
 * @param e  Engine to query.
 * @return   true when paused.
 */
bool irr_engine_paused(const irr_engine_t *e);

/**
 * @brief Number of recorded trace entries.
 *
 * @param e  Engine to query.
 * @return   Trace entry count.
 */
size_t irr_engine_trace_count(const irr_engine_t *e);

/**
 * @brief Borrow the canonical trace array.
 *
 * @param e  Engine to query.
 * @return   Pointer to the first trace entry of the engine-owned array.
 *
 * @note The returned storage is owned by the engine; the caller must not free it.
 */
const irr_trace_entry_t *irr_engine_trace(const irr_engine_t *e);

/**
 * @brief Compare two engines' traces for determinism.
 *
 * @param a  First engine.
 * @param b  Second engine.
 * @return   true when both traces have the same length and identical entries.
 */
bool irr_engine_trace_equal(const irr_engine_t *a, const irr_engine_t *b);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SIM_CORE_ENGINE_H */
