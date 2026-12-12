/**
 * @file query.c
 * @brief Implementation of bounded history range/aggregate queries (see query.h).
 *
 * @req FLS-T-008
 */

#include "shared/data/query.h"

#include <stddef.h>
#include <stdint.h>

/* ---------------------------------------------------------------------------
 * Iteration: physical slots in logical (append/oldest-first) order.
 * ------------------------------------------------------------------------ */

/**
 * @brief Test whether a sample has a trusted time inside [start, end).
 * @param s      Sample.
 * @param start  Inclusive start epoch.
 * @param end    Exclusive end epoch.
 * @return       1 when in range, 0 otherwise.
 */
static uint32_t sample_is_in_range(const irr_history_sample_t *s, int64_t start,
                                   int64_t end)
{
    /* A sample with uncertain time carries an untrusted epoch; range queries
     * only match samples with a trusted epoch. */
    if ((s->flags & IRR_HISTORY_FLAG_TIME_VALID) == 0u) {
        return 0u;
    }
    return (s->ts_epoch >= start && s->ts_epoch < end) ? 1u : 0u;
}

/**
 * @brief Test whether a sample matches a channel filter.
 * @param channel  Channel or IRR_QUERY_CHANNEL_ANY.
 * @param s        Sample.
 * @return         true when the sample matches.
 */
static bool channel_matches(uint8_t channel, const irr_history_sample_t *s)
{
    return channel == IRR_QUERY_CHANNEL_ANY || channel == s->channel;
}

/** @brief Raw range/cursor query over retained samples. */
uint32_t irr_query_range(const irr_history_t *h, uint8_t channel,
                         int64_t start_epoch, int64_t end_epoch, uint32_t cursor,
                         irr_history_sample_t *out, uint32_t out_len,
                         uint32_t *next_cursor)
{
    uint32_t cap = irr_history_capacity(h);
    uint32_t oldest = irr_history_oldest_slot(h);
    uint32_t consumed = 0; /* fully processed records (emitted or filtered) */
    uint32_t emitted = 0;

    for (uint32_t i = 0; i < cap; i++) {
        uint32_t slot = (oldest + i) % cap;
        irr_history_sample_t s;
        if (irr_history_read_physical(h, slot, &s) != IRR_HISTORY_OK) {
            continue; /* corrupted or unused slot: skipped, not fabricated */
        }
        if (consumed < cursor) {
            consumed++;
            continue;
        }
        if (!channel_matches(channel, &s) || !sample_is_in_range(&s, start_epoch, end_epoch)) {
            consumed++; /* filtered: consumed, never revisited for this query */
            continue;
        }
        if (emitted >= out_len) {
            break; /* page full: this record is the first unconsumed (F18) */
        }
        out[emitted++] = s;
        consumed++;
    }

    if (next_cursor != NULL) {
        *next_cursor = consumed;
    }
    return emitted;
}

/** @brief Bucket aggregation over [start, end). */
uint32_t irr_query_aggregate(const irr_history_t *h, uint8_t channel,
                             int64_t start_epoch, int64_t end_epoch,
                             int64_t bucket_sec, irr_query_bucket_t *out,
                             uint32_t out_len, uint32_t *uncertain)
{
    if (uncertain != NULL) {
        *uncertain = 0u;
    }
    if (out_len == 0u || bucket_sec <= 0 || end_epoch <= start_epoch) {
        return 0u;
    }

    uint64_t span = (uint64_t)(end_epoch - start_epoch);
    uint64_t buckets_total = (span + (uint64_t)bucket_sec - 1u) / (uint64_t)bucket_sec;
    uint32_t bucket_limit = (buckets_total < (uint64_t)out_len)
                                ? (uint32_t)buckets_total
                                : out_len;

    uint32_t cap = irr_history_capacity(h);
    uint32_t oldest = irr_history_oldest_slot(h);

    for (uint32_t b = 0; b < bucket_limit; b++) {
        out[b].bucket_start_epoch = start_epoch + (int64_t)b * bucket_sec;
        out[b].count = 0u;
        out[b].gaps = 0u;
        out[b].min = INT32_MAX;
        out[b].max = INT32_MIN;
        out[b].sum = 0;
        out[b].has_data = false;
    }

    uint32_t uncertain_count = 0u;

    for (uint32_t i = 0; i < cap; i++) {
        uint32_t slot = (oldest + i) % cap;
        irr_history_sample_t s;
        int rc = irr_history_read_physical(h, slot, &s);
        if (rc == IRR_HISTORY_ERR_MEDIA) {
            continue; /* corrupted slot: the bucket gaps reflect invalid data */
        }
        if (rc != IRR_HISTORY_OK) {
            continue;
        }
        if (!channel_matches(channel, &s)) {
            continue;
        }
        if ((s.flags & IRR_HISTORY_FLAG_TIME_VALID) == 0u) {
            uncertain_count++; /* uncertain time: preserved, never bucketed */
            continue;
        }
        if (s.ts_epoch < start_epoch || s.ts_epoch >= end_epoch) {
            continue;
        }

        uint64_t bucket_idx = (uint64_t)(s.ts_epoch - start_epoch) / (uint64_t)bucket_sec;
        if (bucket_idx >= (uint64_t)bucket_limit) {
            continue;
        }
        uint32_t b = (uint32_t)bucket_idx;

        if ((s.flags & IRR_HISTORY_FLAG_SAMPLE_VALID) == 0u) {
            out[b].gaps++; /* invalid sample: visible, not averaged */
            continue;
        }
        out[b].has_data = true;
        out[b].count++;
        if (s.value < out[b].min) {
            out[b].min = s.value;
        }
        if (s.value > out[b].max) {
            out[b].max = s.value;
        }
        out[b].sum += (int64_t)s.value;
    }

    if (uncertain != NULL) {
        *uncertain = uncertain_count;
    }
    return bucket_limit;
}

/** @brief Fill typed coverage for a channel over the physical retained ring. */
void irr_query_coverage_fill(const irr_history_t *h, uint8_t channel,
                             irr_query_coverage_t *out)
{
    if (out == NULL) {
        return;
    }
    *out = (irr_query_coverage_t){0};
    out->channel = channel;
    out->complete = false;
    if (h == NULL) {
        return;
    }

    out->retained = irr_history_count(h);
    out->capacity = irr_history_capacity(h);
    out->evicted = irr_history_evicted(h);
    out->gaps = irr_history_gaps(h);
    out->wrapped = h->wrapped;
    out->ring_exhausted = h->wrapped;

    uint32_t cap = irr_history_capacity(h);
    for (uint32_t slot = 0; slot < cap; slot++) {
        irr_history_sample_t s;
        int rc = irr_history_read_physical(h, slot, &s);
        if (rc == IRR_HISTORY_ERR_MEDIA) {
            out->unreadable++;
            continue;
        }
        if (rc != IRR_HISTORY_OK) {
            out->empty++;
            continue;
        }
        out->readable++;
        if (!channel_matches(channel, &s)) {
            continue;
        }
        out->matching++;
        if ((s.flags & IRR_HISTORY_FLAG_TIME_VALID) == 0u) {
            out->unknown_time++;
        } else if ((s.flags & IRR_HISTORY_FLAG_SAMPLE_VALID) == 0u) {
            out->invalid_samples++;
        }
    }
}

/** @brief Mean of a bucket (integer truncation), or 0 when empty. */
int32_t irr_query_bucket_mean(const irr_query_bucket_t *b)
{
    if (b->count == 0u) {
        return 0;
    }
    return (int32_t)(b->sum / (int64_t)b->count);
}

/** @brief Target self-check: a two-sample series aggregates to a correct mean. */
int irr_query_selfcheck(void)
{
    static uint8_t backing[8u * IRR_HISTORY_ENTRY_SIZE];
    irr_media_t media;
    irr_history_t h;

    for (size_t i = 0; i < sizeof(backing); i++) {
        backing[i] = 0xFFu;
    }
    irr_media_init(&media, IRR_MEDIA_FRAM, backing, sizeof(backing), 1u);
    irr_history_init(&h, &media, 0, 8u);

    uint8_t f = (uint8_t)(IRR_HISTORY_FLAG_TIME_VALID | IRR_HISTORY_FLAG_SAMPLE_VALID);
    if (irr_history_append(&h, IRR_HISTORY_CH_TELEMETRY, f, 1000, 20) != IRR_HISTORY_OK) {
        return 1;
    }
    if (irr_history_append(&h, IRR_HISTORY_CH_TELEMETRY, f, 1099, 40) != IRR_HISTORY_OK) {
        return 1;
    }

    irr_query_bucket_t b;
    uint32_t uncertain = 0u;
    if (irr_query_aggregate(&h, IRR_QUERY_CHANNEL_ANY, 1000, 1100, 100, &b, 1u,
                            &uncertain) != 1u) {
        return 1;
    }
    if (!b.has_data || b.count != 2u) {
        return 1;
    }
    return (irr_query_bucket_mean(&b) == 30) ? 0 : 1;
}
