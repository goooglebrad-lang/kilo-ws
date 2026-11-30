#ifndef IRR_SHARED_CONTROL_TIME_H
#define IRR_SHARED_CONTROL_TIME_H

/**
 * @file time.h
 * @brief Two-clock time contract shared by the portable controller core and the
 *        simulator.
 *
 * @req SYS-T-016
 *
 * Two distinct notions of time are used and never conflated:
 *
 * - **Monotonic microseconds** (@ref irr_time_us): a virtual monotonic clock
 *   used for leases, deadlines, event ordering and actuator safety. It never
 *   jumps and is never derived from wall-clock time.
 * - **Calendar time** (@ref irr_calendar_t): UTC wall-clock time with a
 *   validity flag and a configured local offset. Calendar time drives
 *   schedules only; it can be invalid (no RTC sync), jump forwards/backwards,
 *   and can never extend an actuator lease.
 *
 * All arithmetic is saturating: a computed deadline can never wrap to a
 * negative or past value (see @ref IRR_TIME_NEVER).
 */

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Monotonic virtual time in microseconds.
 *
 * Used for every safety-relevant duration: leases, delivery deadlines, permit
 * expiry and event ordering.
 */
typedef int64_t irr_time_us;

/**
 * @brief Reserved value meaning "no deadline / never".
 *
 * Saturating addition clamps to this value, so it is the maximum representable
 * monotonic instant.
 */
#define IRR_TIME_NEVER INT64_MAX

/** Single-task extension of a wrapping 32-bit, 1 ms tick source. Initialize to
 * zero before the first sample; sample at least once per full 32-bit period.
 * This is elapsed boot time, not continuity across tick-source reset/reboot. */
typedef struct {
    irr_time_us elapsed_us;
    uint32_t previous_tick;
} irr_tick_clock_t;

/** Accumulate unsigned modular tick deltas, saturating instead of rolling back.
 * Only the owning task may update this state; it is not an ISR/shared clock. */
irr_time_us irr_time_tick_ms(irr_tick_clock_t *clock, uint32_t tick);

/**
 * @brief Calendar (UTC wall-clock) time with validity and local offset.
 *
 * Drives schedules only. A consumer must check @ref irr_calendar_t::valid
 * before treating the fields as authoritative; an invalid calendar cannot
 * extend an actuator lease.
 */
typedef struct {
    uint16_t year;           /**< 1..9999 */
    uint8_t month;           /**< 1..12 */
    uint8_t day;             /**< 1..31 */
    uint8_t hour;            /**< 0..23 */
    uint8_t minute;          /**< 0..59 */
    uint8_t second;          /**< 0..59 */
    uint16_t millis;         /**< 0..999 */
    bool valid;              /**< false when RTC/time sync is unavailable */
    int16_t utc_offset_min;  /**< configured local UTC offset, minutes */
} irr_calendar_t;

/**
 * @brief Saturating monotonic addition.
 *
 * @param base      Starting monotonic instant (microseconds).
 * @param delta_us  Signed delta to add.
 * @return          @p base + @p delta_us, clamped to @ref IRR_TIME_NEVER on
 *                  overflow so a computed deadline can never wrap negative.
 *
 * @note Used for every deadline computation; callers do not need to check for
 *       overflow themselves.
 */
irr_time_us irr_time_add_us(irr_time_us base, int64_t delta_us);

/**
 * @brief Saturating duration between two monotonic instants (end - start).
 *
 * @param start  Earlier (or later) instant.
 * @param end    Later (or earlier) instant.
 * @return       Non-negative duration in microseconds; 0 when @p end <= @p start.
 */
irr_time_us irr_time_between(irr_time_us start, irr_time_us end);

/**
 * @brief Compare two monotonic instants.
 *
 * @param a  First instant.
 * @param b  Second instant.
 * @return   <0 if @p a < @p b, 0 if equal, >0 if @p a > @p b.
 */
int irr_time_compare(irr_time_us a, irr_time_us b);

/**
 * @brief Test whether a monotonic deadline has been reached.
 *
 * @param deadline  Absolute monotonic deadline.
 * @param now       Current monotonic instant.
 * @return          true when @p deadline <= @p now (the deadline is due).
 *
 * @note Expiry wins at the exact boundary: a lease/deadline is due when it
 *       equals @p now.
 */
bool irr_time_is_due(irr_time_us deadline, irr_time_us now);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_CONTROL_TIME_H */
