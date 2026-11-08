/**
 * @file clock_authority.c
 * @brief Implementation of the clock authority (see clock_authority.h).
 *
 * @req SYS-T-004
 */

#include "shared/control/clock_authority.h"

#include <string.h>

#include "shared/control/scheduler.h" /* irr_calendar_to_epoch / irr_epoch_to_calendar */

/** @brief Microseconds per second. */
#define IRR_CLOCK_US_PER_SECOND 1000000u
/** @brief Microseconds per millisecond. */
#define IRR_CLOCK_US_PER_MILLI 1000
/** @brief Milliseconds per minute. */
#define IRR_CLOCK_MS_PER_MINUTE 60000
/** @brief Minimum fixed UTC offset in minutes. */
#define IRR_CLOCK_MIN_OFFSET (-1439)
/** @brief Maximum fixed UTC offset in minutes. */
#define IRR_CLOCK_MAX_OFFSET 1439

/**
 * @brief Test whether a usable holdover/error policy is configured.
 * @param c  Clock authority.
 * @return   true when limits are finite and configured.
 */
static bool clock_limits_defined(const irr_clock_authority_t *c)
{
    return c != NULL && c->limits_configured && c->max_holdover_us >= 0 &&
           c->max_holdover_us < IRR_TIME_NEVER &&
           c->max_error_us != UINT64_MAX;
}

/**
 * @brief Test whether a source is one that may supply a sample.
 * @param source  Time source.
 * @return        true for RTC, NTP or MANUAL.
 */
static bool clock_source_known(irr_clock_source_t source)
{
    return source == IRR_CLOCK_SRC_RTC || source == IRR_CLOCK_SRC_NTP ||
           source == IRR_CLOCK_SRC_MANUAL;
}

/**
 * @brief Validate a UTC calendar sample (fields, month length, offset 0).
 * @param utc  Calendar sample.
 * @return     true when the sample is a full valid Gregorian UTC calendar.
 */
static bool clock_utc_calendar_valid(const irr_calendar_t *utc)
{
    if (utc == NULL || !utc->valid) {
        return false;
    }
    if (utc->year < 1 || utc->year > 9999) {
        return false;
    }
    if (utc->month < 1 || utc->month > 12) {
        return false;
    }
    int days = irr_days_in_month((int)utc->year, (int)utc->month);
    if (utc->day < 1 || utc->day > (uint8_t)days) {
        return false;
    }
    if (utc->hour > 23 || utc->minute > 59 || utc->second > 59) {
        return false;
    }
    if (utc->millis > 999) {
        return false;
    }
    /* Samples are UTC; the local offset is configured separately. */
    return utc->utc_offset_min == 0;
}

/**
 * @brief Saturating unsigned 64-bit addition.
 * @param a  First operand.
 * @param b  Second operand.
 * @return   Sum, clamped to UINT64_MAX.
 */
static uint64_t saturating_add_u64(uint64_t a, uint64_t b)
{
    return a > UINT64_MAX - b ? UINT64_MAX : a + b;
}

/**
 * @brief Compute ceil(a * b / d) with uint64 only, saturating at UINT64_MAX.
 *
 * The product can exceed 64 bits (holdover up to IRR_TIME_NEVER-1 and slew up
 * to UINT64_MAX), so the multiplication and division are fused: the quotient
 * and remainder are carried through each bit of @p b. Fractional microseconds
 * round up because a nonzero remainder adds one to the quotient.
 *
 * @param a  Multiplicand.
 * @param b  Multiplier.
 * @param d  Divisor.
 * @return   Saturating ceiling quotient.
 */
static uint64_t mul_div_ceil_u64_sat(uint64_t a, uint64_t b, uint64_t d)
{
    if (a == 0 || b == 0) {
        return 0;
    }
    if (d == 0) {
        return UINT64_MAX;
    }

    uint64_t add_q = a / d;
    uint64_t add_r = a % d;
    uint64_t q = 0;
    uint64_t r = 0;

    for (int bit = 63; bit >= 0; --bit) {
        /* double (q, r) */
        if (q > UINT64_MAX / 2u) {
            return UINT64_MAX;
        }
        q *= 2u;
        if (r >= d - r) {
            q = saturating_add_u64(q, 1u);
            r = r - (d - r);
        } else {
            r += r;
        }
        if (q == UINT64_MAX) {
            return UINT64_MAX;
        }

        if ((b >> bit) & 1u) {
            /* add a == add_q * d + add_r */
            uint64_t next_r = r + add_r;
            uint64_t carry = 0;
            if (next_r >= d) {
                next_r -= d;
                carry = 1;
            }
            r = next_r;
            q = saturating_add_u64(q, add_q);
            q = saturating_add_u64(q, carry);
            if (q == UINT64_MAX) {
                return UINT64_MAX;
            }
        }
    }

    if (r != 0) {
        q = saturating_add_u64(q, 1u);
    }
    return q;
}

/**
 * @brief Floor division for a signed value and positive divisor.
 * @param value    Dividend.
 * @param divisor  Positive divisor.
 * @return         value / divisor rounded towards negative infinity.
 */
static int64_t floor_div_i64(int64_t value, int64_t divisor)
{
    int64_t q = value / divisor;
    if (value % divisor < 0) {
        --q;
    }
    return q;
}

/** @brief Reset to the safe unsynced state (no limits, no valid wall-clock). */
void irr_clock_init(irr_clock_authority_t *c)
{
    if (c == NULL) {
        return;
    }
    memset(c, 0, sizeof(*c));
    c->source = IRR_CLOCK_SRC_UNSYNCED;
    c->utc.valid = false;
    c->synced_at_us = 0;
    c->limits_configured = false;
}

/** @brief Record a boot/reset and invalidate any in-flight wall-clock. */
void irr_clock_note_reset(irr_clock_authority_t *c, uint32_t boot_id,
                          irr_clock_reset_reason_t reason)
{
    if (c == NULL) {
        return;
    }
    c->boot_id = boot_id;
    c->reset_reason = (unsigned)reason <= IRR_CLOCK_RST_SOFTWARE
                          ? reason : IRR_CLOCK_RST_UNKNOWN;
    if (c->restart_count != UINT32_MAX) {
        c->restart_count++;
    }
    /* A reset invalidates any in-flight wall-clock: holdover restarts. */
    c->source = IRR_CLOCK_SRC_UNSYNCED;
    c->utc.valid = false;
    c->synced_at_us = 0;
    if (c->generation != UINT64_MAX) {
        ++c->generation;
    }
}

/** @brief Configure the finite holdover/error policy. */
bool irr_clock_set_limits(irr_clock_authority_t *c, irr_time_us max_holdover_us,
                          uint64_t max_error_us)
{
    if (c == NULL) {
        return false;
    }
    if (max_holdover_us < 0 || max_holdover_us >= IRR_TIME_NEVER ||
        max_error_us == UINT64_MAX) {
        return false;
    }
    if (c->limits_configured && c->max_holdover_us == max_holdover_us &&
        c->max_error_us == max_error_us) {
        return true;
    }
    if (c->generation >= UINT64_MAX - 1u) {
        return false;
    }
    c->max_holdover_us = max_holdover_us;
    c->max_error_us = max_error_us;
    c->limits_configured = true;
    ++c->generation;
    return true;
}

/** @brief Set the configured fixed UTC offset within -1439..1439 minutes. */
bool irr_clock_set_fixed_offset(irr_clock_authority_t *c, int16_t offset_min)
{
    if (c == NULL || offset_min < IRR_CLOCK_MIN_OFFSET ||
        offset_min > IRR_CLOCK_MAX_OFFSET) {
        return false;
    }
    if (c->fixed_offset_min == offset_min) {
        return true;
    }
    if (c->generation >= UINT64_MAX - 1u) {
        return false;
    }
    c->fixed_offset_min = offset_min;
    ++c->generation;
    return true;
}

/** @brief Validate and atomically commit a UTC wall-clock sample. */
bool irr_clock_set_utc(irr_clock_authority_t *c, irr_clock_source_t source,
                       const irr_calendar_t *utc, irr_time_us now_us,
                       uint64_t error_bound_us, uint64_t error_slew_ppm)
{
    if (c == NULL || !clock_source_known(source)) {
        return false;
    }
    if (!clock_utc_calendar_valid(utc)) {
        return false;
    }
    if (!clock_limits_defined(c)) {
        return false;
    }
    if (now_us < 0 || now_us == IRR_TIME_NEVER) {
        return false;
    }
    if (error_bound_us > c->max_error_us) {
        return false;
    }
    if (c->generation >= UINT64_MAX - 1u ||
        (c->source != IRR_CLOCK_SRC_UNSYNCED && now_us < c->synced_at_us)) {
        return false;
    }

    /* All checks passed: commit the sample atomically. */
    c->source = source;
    c->utc = *utc;
    c->utc.valid = true;
    c->synced_at_us = now_us;
    c->error_bound_us = error_bound_us;
    c->error_slew_ppm = error_slew_ppm;
    ++c->generation;
    return true;
}

/** @brief Elapsed holdover since the last sync, or IRR_TIME_NEVER when unbounded. */
irr_time_us irr_clock_holdover_us(const irr_clock_authority_t *c,
                                  irr_time_us now_us)
{
    if (c == NULL || !clock_limits_defined(c) ||
        c->source == IRR_CLOCK_SRC_UNSYNCED || !c->utc.valid) {
        return IRR_TIME_NEVER; /* unbounded: no valid sync */
    }
    if (now_us < 0 || now_us == IRR_TIME_NEVER || now_us < c->synced_at_us) {
        return IRR_TIME_NEVER;
    }
    return irr_time_between(c->synced_at_us, now_us);
}

/** @brief Estimated error bound, grown by slew over the holdover. */
uint64_t irr_clock_error_bound_us(const irr_clock_authority_t *c,
                                  irr_time_us now_us)
{
    irr_time_us hold = irr_clock_holdover_us(c, now_us);
    if (hold == IRR_TIME_NEVER) {
        return UINT64_MAX; /* unbounded: no valid sync */
    }
    /* bound = base + ceil(slew_ppm * holdover_us / 1e6), saturating. */
    uint64_t grow = mul_div_ceil_u64_sat(
        (uint64_t)hold, c->error_slew_ppm, IRR_CLOCK_US_PER_SECOND);
    return saturating_add_u64(c->error_bound_us, grow);
}

/** @brief Test whether the wall-clock is currently usable for scheduling. */
bool irr_clock_valid(const irr_clock_authority_t *c, irr_time_us now_us)
{
    if (!clock_limits_defined(c) || c->generation == UINT64_MAX) {
        return false;
    }
    if (!clock_source_known(c->source) || !c->utc.valid) {
        return false;
    }
    if (!clock_utc_calendar_valid(&c->utc)) {
        return false;
    }
    irr_time_us hold = irr_clock_holdover_us(c, now_us);
    if (hold == IRR_TIME_NEVER || hold > c->max_holdover_us) {
        return false;
    }
    return irr_clock_error_bound_us(c, now_us) <= c->max_error_us;
}

/** @brief Derive the local wall-clock (UTC + fixed offset) at a monotonic instant. */
bool irr_clock_local_now(const irr_clock_authority_t *c, irr_time_us now_us,
                         irr_calendar_t *out)
{
    if (out == NULL) {
        return false;
    }
    if (!irr_clock_valid(c, now_us) ||
        c->fixed_offset_min < IRR_CLOCK_MIN_OFFSET ||
        c->fixed_offset_min > IRR_CLOCK_MAX_OFFSET) {
        memset(out, 0, sizeof(*out));
        out->valid = false;
        return false;
    }

    irr_time_us hold = irr_clock_holdover_us(c, now_us);
    if (hold == IRR_TIME_NEVER) {
        memset(out, 0, sizeof(*out));
        out->valid = false;
        return false;
    }

    /* Work in milliseconds so the sample's millisecond offset is preserved
     * across the fixed offset and elapsed holdover. */
    int64_t utc_epoch_ms = irr_calendar_to_epoch(&c->utc) * 1000;
    int64_t local_ms = utc_epoch_ms + (int64_t)c->utc.millis +
                       (int64_t)(hold / IRR_CLOCK_US_PER_MILLI) +
                       (int64_t)c->fixed_offset_min * IRR_CLOCK_MS_PER_MINUTE;

    /* Bound the result to the representable Gregorian calendar (years 1..9999)
     * rather than letting the conversion wrap the year. */
    irr_calendar_t first = {0};
    irr_calendar_t last = {0};
    first.year = 1;
    first.month = 1;
    first.day = 1;
    last.year = 9999;
    last.month = 12;
    last.day = 31;
    last.hour = 23;
    last.minute = 59;
    last.second = 59;
    last.millis = 999;
    int64_t min_ms = irr_calendar_to_epoch(&first) * 1000;
    int64_t max_ms = irr_calendar_to_epoch(&last) * 1000 + 999;
    if (local_ms < min_ms || local_ms > max_ms) {
        memset(out, 0, sizeof(*out));
        out->valid = false;
        return false;
    }

    int64_t local_s = floor_div_i64(local_ms, 1000);
    int64_t local_rem_ms = local_ms - local_s * 1000;
    irr_epoch_to_calendar(local_s, out);
    out->millis = (uint16_t)local_rem_ms;
    out->utc_offset_min = c->fixed_offset_min;
    out->valid = true;
    return true;
}

/** @brief Capture read-only clock evidence at one monotonic instant. */
bool irr_clock_snapshot(const irr_clock_authority_t *c, irr_time_us now_us,
                         irr_clock_snapshot_t *out)
{
    if (c == NULL || out == NULL || now_us < 0 || now_us == IRR_TIME_NEVER) {
        return false;
    }
    irr_clock_snapshot_t snapshot;
    memset(&snapshot, 0, sizeof(snapshot));
    snapshot.monotonic_us = now_us;
    snapshot.source = c->source;
    snapshot.fixed_offset_min = c->fixed_offset_min;
    snapshot.holdover_us = irr_clock_holdover_us(c, now_us);
    snapshot.error_bound_us = irr_clock_error_bound_us(c, now_us);
    snapshot.generation = c->generation;
    snapshot.boot_id = c->boot_id;
    snapshot.reset_reason = c->reset_reason;
    snapshot.restart_count = c->restart_count;
    snapshot.limits_configured = c->limits_configured;
    irr_clock_authority_t utc = *c;
    utc.fixed_offset_min = 0;
    (void)irr_clock_local_now(&utc, now_us, &snapshot.utc);
    snapshot.valid = irr_clock_local_now(c, now_us, &snapshot.local);
    *out = snapshot;
    return true;
}

/** @brief Target self-check: sync, local offset and local-time derivation. */
int irr_clock_selfcheck(void)
{
    irr_clock_authority_t c;
    irr_clock_init(&c);

    if (!irr_clock_set_limits(&c, (irr_time_us)10 * IRR_CLOCK_US_PER_SECOND,
                              100000u)) {
        return 1;
    }

    irr_calendar_t utc;
    memset(&utc, 0, sizeof(utc));
    utc.year = 2026;
    utc.month = 1;
    utc.day = 1;
    utc.hour = 6;
    utc.minute = 0;
    utc.valid = true;
    utc.utc_offset_min = 0;

    if (!irr_clock_set_utc(&c, IRR_CLOCK_SRC_NTP, &utc, 0, 0, 1000)) {
        return 1;
    }
    if (!irr_clock_set_fixed_offset(&c, 60)) { /* UTC+1 */
        return 1;
    }
    if (!irr_clock_valid(&c, 1000000)) {
        return 1;
    }

    irr_calendar_t local;
    if (!irr_clock_local_now(&c, 1000000, &local)) {
        return 1;
    }
    /* One second after 06:00 UTC, at UTC+1 -> 07:00:01 local. */
    if (!local.valid || local.hour != 7 || local.minute != 0 ||
        local.second != 1 || local.utc_offset_min != 60) {
        return 1;
    }
    return 0;
}
