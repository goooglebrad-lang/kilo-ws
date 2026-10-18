#ifndef IRR_SHARED_DATA_QUERY_H
#define IRR_SHARED_DATA_QUERY_H

/*
 * Bounded history queries (S15), shared C11 over irr_history_t.
 *
 * Raw range/cursor queries return samples in append order filtered by channel
 * and a half-open UTC epoch range [start, end). Aggregation partitions the
 * range into fixed-size buckets with exact edges and reduces each to
 * count/min/max/sum (mean = sum/count); invalid samples inside a bucket are
 * counted as visible gaps rather than averaged, and samples with uncertain
 * time are reported separately and never fabricated into a bucket.
 */

#include <stdbool.h>
#include <stdint.h>

#include "shared/data/history.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IRR_QUERY_CHANNEL_ANY 0xFFu

typedef struct {
    int64_t bucket_start_epoch; /* exact, closed bucket edge */
    uint32_t count;             /* valid samples reduced */
    uint32_t gaps;              /* invalid samples present in the bucket */
    int32_t min;
    int32_t max;
    int64_t sum;
    bool has_data;
} irr_query_bucket_t;

/* Raw range query. Iterates from cursor, returns up to out_len samples whose
 * channel matches and whose (valid-time) epoch is in [start, end). Writes the
 * continuation cursor to *next_cursor (cursor + samples emitted). Returns the
 * number of samples written. */
uint32_t irr_query_range(const irr_history_t *h, uint8_t channel,
                         int64_t start_epoch, int64_t end_epoch, uint32_t cursor,
                         irr_history_sample_t *out, uint32_t out_len,
                         uint32_t *next_cursor);

/* Bucket aggregation over [start, end). Writes at most out_len buckets; each
 * bucket covers [start + i*bucket_sec, start + (i+1)*bucket_sec). Samples with
 * uncertain time anywhere in the store are counted into *uncertain and are not
 * bucketed. Returns the number of buckets written. */
uint32_t irr_query_aggregate(const irr_history_t *h, uint8_t channel,
                             int64_t start_epoch, int64_t end_epoch,
                             int64_t bucket_sec, irr_query_bucket_t *out,
                             uint32_t out_len, uint32_t *uncertain);

/* Mean of a bucket (integer truncation), or 0 when the bucket is empty. */
int32_t irr_query_bucket_mean(const irr_query_bucket_t *b);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_DATA_QUERY_H */
