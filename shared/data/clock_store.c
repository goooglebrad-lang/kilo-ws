/**
 * @file clock_store.c
 * @brief Implementation of the journal-backed clock checkpoint store (see
 *        clock_store.h).
 *
 * @req FLS-T-010
 */

#include "shared/data/clock_store.h"

#include <string.h>

/** @brief Version 1, little endian, fixed 76-byte payload. */
#define PAYLOAD_SIZE IRR_CLOCK_STORE_PAYLOAD_SIZE
_Static_assert(PAYLOAD_SIZE <= IRR_JOURNAL_MAX_PAYLOAD, "clock checkpoint fits journal payload");

/**
 * @brief Store a little-endian fixed-width unsigned value.
 * @param p  Destination.
 * @param v  Value.
 * @param n  Byte width.
 */
static void put(uint8_t *p, uint64_t v, unsigned n)
{
    for (unsigned i = 0; i < n; ++i) {
        p[i] = (uint8_t)(v >> (8u * i));
    }
}

/**
 * @brief Load a little-endian fixed-width unsigned value.
 * @param p  Source.
 * @param n  Byte width.
 * @return   Value.
 */
static uint64_t get(const uint8_t *p, unsigned n)
{
    uint64_t v = 0;
    for (unsigned i = n; i > 0; --i) {
        v = (v << 8) | p[i - 1u];
    }
    return v;
}

/**
 * @brief Validate a clock authority before encoding or after decoding.
 * @param c  Clock authority.
 * @return   true when the state is internally consistent.
 */
static bool validate(const irr_clock_authority_t *c)
{
    irr_clock_authority_t probe;
    irr_clock_init(&probe);
    if (c->generation == UINT64_MAX || (unsigned)c->source > IRR_CLOCK_SRC_MANUAL ||
        (unsigned)c->reset_reason > IRR_CLOCK_RST_SOFTWARE ||
        !irr_clock_set_fixed_offset(&probe, c->fixed_offset_min) ||
        c->synced_at_us < 0 || c->synced_at_us == IRR_TIME_NEVER ||
        c->error_bound_us == UINT64_MAX ||
        (c->source == IRR_CLOCK_SRC_UNSYNCED && c->synced_at_us != 0)) {
        return false;
    }
    if (c->limits_configured) {
        if (!irr_clock_set_limits(&probe, c->max_holdover_us, c->max_error_us)) {
            return false;
        }
    } else if (c->max_holdover_us != 0 || c->max_error_us != 0) {
        return false;
    }
    if ((c->source == IRR_CLOCK_SRC_UNSYNCED) != !c->utc.valid ||
        (c->source != IRR_CLOCK_SRC_UNSYNCED && !c->limits_configured)) {
        return false;
    }
    /* Invalid UTC may be a zero initial calendar or a historical sample. */
    if (c->utc.year == 0 && c->utc.month == 0 && c->utc.day == 0 &&
        c->utc.hour == 0 && c->utc.minute == 0 && c->utc.second == 0 &&
        c->utc.millis == 0 && c->utc.utc_offset_min == 0 && !c->utc.valid) {
        return true;
    }
    irr_calendar_t utc = c->utc;
    utc.valid = true;
    irr_clock_init(&probe);
    return irr_clock_set_limits(&probe, IRR_TIME_NEVER - 1, UINT64_MAX - 1u) &&
           irr_clock_set_utc(&probe, IRR_CLOCK_SRC_MANUAL, &utc, 0, 0, 0);
}

/**
 * @brief Encode a clock authority into the fixed 76-byte payload.
 * @param p  Destination payload.
 * @param c  Clock authority.
 */
static void encode(uint8_t *p, const irr_clock_authority_t *c)
{
    memset(p, 0, PAYLOAD_SIZE);
    p[0] = 1; p[1] = (uint8_t)c->source; p[2] = c->utc.valid ? 1u : 0u;
    p[3] = c->limits_configured ? 1u : 0u;
    put(p + 4, c->utc.year, 2); p[6] = c->utc.month; p[7] = c->utc.day;
    p[8] = c->utc.hour; p[9] = c->utc.minute; p[10] = c->utc.second;
    put(p + 11, c->utc.millis, 2); put(p + 13, (uint16_t)c->utc.utc_offset_min, 2);
    put(p + 15, (uint16_t)c->fixed_offset_min, 2);
    put(p + 17, (uint64_t)c->synced_at_us, 8); put(p + 25, c->error_bound_us, 8);
    put(p + 33, c->error_slew_ppm, 8); put(p + 41, c->boot_id, 4);
    p[45] = (uint8_t)c->reset_reason; put(p + 46, c->restart_count, 4);
    put(p + 50, (uint64_t)c->max_holdover_us, 8); put(p + 58, c->max_error_us, 8);
    put(p + 66, c->generation, 8);
}

/**
 * @brief Reinterpret a 16-bit two's-complement value.
 * @param value  Raw value.
 * @return       Signed value.
 */
static int16_t signed16(uint16_t value)
{
    return value <= INT16_MAX ? (int16_t)value : (int16_t)((int32_t)value - 65536);
}

/**
 * @brief Decode and validate a clock checkpoint payload.
 * @param p  Payload bytes.
 * @param n  Payload length.
 * @param c  Receives the clock authority.
 * @return   true when the payload is valid.
 */
static bool decode(const uint8_t *p, uint8_t n, irr_clock_authority_t *c)
{
    if (n != PAYLOAD_SIZE || p[0] != 1u || p[2] > 1u || p[3] > 1u ||
        p[74] != 0u || p[75] != 0u || get(p + 17, 8) >= (uint64_t)IRR_TIME_NEVER ||
        get(p + 50, 8) >= (uint64_t)IRR_TIME_NEVER) {
        return false;
    }
    irr_clock_init(c);
    c->source = (irr_clock_source_t)p[1]; c->utc.valid = p[2] != 0u;
    c->limits_configured = p[3] != 0u; c->utc.year = (uint16_t)get(p + 4, 2);
    c->utc.month = p[6]; c->utc.day = p[7]; c->utc.hour = p[8];
    c->utc.minute = p[9]; c->utc.second = p[10]; c->utc.millis = (uint16_t)get(p + 11, 2);
    c->utc.utc_offset_min = signed16((uint16_t)get(p + 13, 2));
    c->fixed_offset_min = signed16((uint16_t)get(p + 15, 2));
    c->synced_at_us = (irr_time_us)get(p + 17, 8); c->error_bound_us = get(p + 25, 8);
    c->error_slew_ppm = get(p + 33, 8); c->boot_id = (uint32_t)get(p + 41, 4);
    c->reset_reason = (irr_clock_reset_reason_t)p[45];
    c->restart_count = (uint32_t)get(p + 46, 4);
    c->max_holdover_us = (irr_time_us)get(p + 50, 8); c->max_error_us = get(p + 58, 8);
    c->generation = get(p + 66, 8);
    return validate(c);
}

/** @brief Bind a clock store to a journal region. */
void irr_clock_store_init(irr_clock_store_t *s, irr_media_t *media,
                          uint32_t base_off, uint32_t region_size)
{
    if (s == NULL) return;
    memset(s, 0, sizeof(*s));
    irr_journal_init(&s->journal, media, base_off, region_size);
}

/** @brief Recover the newest clock checkpoint from the journal. */
bool irr_clock_store_recover(irr_clock_store_t *s, irr_clock_authority_t *out,
                             bool *has_checkpoint)
{
    if (s == NULL || out == NULL || has_checkpoint == NULL) return false;
    s->ready = false;
    (void)irr_journal_recover(&s->journal);
    if (!s->journal.ready) return false;
    uint32_t off = 0;
    uint64_t generation = 0;
    uint64_t expected_seq = 1;
    bool has = false;
    irr_clock_authority_t latest;
    while (off < s->journal.head) {
        uint8_t buf[IRR_JOURNAL_HEADER_SIZE + IRR_JOURNAL_MAX_PAYLOAD + IRR_JOURNAL_CRC_SIZE];
        uint8_t payload[IRR_JOURNAL_MAX_PAYLOAD], kind, len;
        uint64_t seq;
        uint32_t remaining = s->journal.head - off;
        uint32_t want = remaining < sizeof(buf) ? remaining : (uint32_t)sizeof(buf);
        if (irr_media_read(s->journal.media, s->journal.base_off + off, buf, want) != IRR_MEDIA_OK) return false;
        uint32_t size = irr_journal_decode(buf, want, &seq, &kind, payload, &len);
        irr_clock_authority_t current;
        if (size == 0u || seq != expected_seq || kind != IRR_JOURNAL_KIND_CHECKPOINT ||
            !decode(payload, len, &current) || (has && current.generation < generation)) return false;
        latest = current; generation = current.generation; has = true; off += size; ++expected_seq;
    }
    s->generation = generation; s->has_checkpoint = has; s->ready = true;
    if (has) {
        latest.source = IRR_CLOCK_SRC_UNSYNCED; latest.utc.valid = false; latest.synced_at_us = 0;
        *out = latest;
    }
    *has_checkpoint = has;
    return true;
}

/** @brief Append a validated clock checkpoint. */
bool irr_clock_store_save(irr_clock_store_t *s, const irr_clock_authority_t *c)
{
    if (s == NULL || c == NULL || !s->ready || !validate(c) ||
        (s->has_checkpoint && c->generation < s->generation)) return false;
    uint8_t payload[PAYLOAD_SIZE];
    encode(payload, c);
    if (irr_journal_append(&s->journal, IRR_JOURNAL_KIND_CHECKPOINT, payload, sizeof(payload)) == 0u) {
        if (!s->journal.ready) s->ready = false;
        return false;
    }
    s->generation = c->generation; s->has_checkpoint = true;
    return true;
}
