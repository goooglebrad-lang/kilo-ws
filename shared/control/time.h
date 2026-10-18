#ifndef IRR_SHARED_CONTROL_TIME_H
#define IRR_SHARED_CONTROL_TIME_H

/*
 * Time contracts shared by the portable controller core and the simulator.
 *
 * Two distinct notions of time are used and never conflated:
 *  - Monotonic microseconds (irr_time_us): a virtual monotonic clock used for
 *    leases, deadlines, event ordering and actuator safety. It never jumps and
 *    is never derived from wall-clock time.
 *  - Calendar time (irr_calendar_t): UTC wall-clock time with a validity flag
 *    and a configured local offset. Calendar time drives schedules only; it
 *    can be invalid (no RTC sync), jump forwards/backwards, and cannot extend
 *    an actuator lease.
 */

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Monotonic virtual time in microseconds. */
typedef int64_t irr_time_us;

/* Reserved value meaning "no deadline / never". */
#define IRR_TIME_NEVER INT64_MAX

/* Calendar (UTC wall-clock) time with validity and local offset. */
typedef struct {
    uint16_t year;           /* 1..9999 */
    uint8_t month;           /* 1..12 */
    uint8_t day;             /* 1..31 */
    uint8_t hour;            /* 0..23 */
    uint8_t minute;          /* 0..59 */
    uint8_t second;          /* 0..59 */
    uint16_t millis;         /* 0..999 */
    bool valid;              /* false when RTC/time sync is unavailable */
    int16_t utc_offset_min;  /* configured local UTC offset, minutes */
} irr_calendar_t;

/*
 * Saturating monotonic addition. Clamps to IRR_TIME_NEVER on overflow so a
 * computed deadline can never wrap to a negative/past value.
 */
irr_time_us irr_time_add_us(irr_time_us base, int64_t delta_us);

/*
 * Saturating duration between two monotonic instants (end - start), never
 * negative: returns 0 when end <= start.
 */
irr_time_us irr_time_between(irr_time_us start, irr_time_us end);

/* Compare two monotonic instants: <0, 0, >0. */
int irr_time_compare(irr_time_us a, irr_time_us b);

/* True when a monotonic deadline is still in the future (or equal). */
bool irr_time_is_due(irr_time_us deadline, irr_time_us now);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_CONTROL_TIME_H */
