#ifndef IRR_SHARED_DATA_QUERY_H
#define IRR_SHARED_DATA_QUERY_H

/**
 * @file query.h
 * @brief Bounded history queries (S15), shared C11 over irr_history_t.
 *
 * @req FLS-T-008
 *
 * Raw range/cursor queries return samples in append order filtered by channel
 * and a half-open UTC epoch range [start, end). Aggregation partitions the
 * range into fixed-size buckets with exact edges and reduces each to
 * count/min/max/sum (mean = sum/count); invalid samples inside a bucket are
 * counted as visible gaps rather than averaged, and samples with uncertain time
 * are reported separately and never fabricated into a bucket.
 */

#include <stdbool.h>
#include <stdint.h>

#include "shared/data/history.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Channel selector matching any channel. */
#define IRR_QUERY_CHANNEL_ANY 0xFFu

/** @brief One aggregated time bucket. */
typedef struct {
    int64_t bucket_start_epoch; /**< Exact, closed bucket edge. */
    uint32_t count;             /**< Valid samples reduced. */
    uint32_t gaps;              /**< Invalid samples present in the bucket. */
    int32_t min;                /**< Minimum valid value. */
    int32_t max;                /**< Maximum valid value. */
    int64_t sum;                /**< Sum of valid values. */
    bool has_data;              /**< At least one valid sample. */
} irr_query_bucket_t;

/**
 * @brief Typed retained-source coverage for one channel filter.
 *
 * Counters describe the physical ring, not a requested range. @c complete is
 * always false: a retained ring is not a complete history. A wrapped ring has
 * discarded samples and therefore reports ring_exhausted=true even when every
 * remaining slot is valid.
 */
typedef struct {
    uint8_t channel;       /**< Channel filter used for the counts. */
    uint32_t retained;     /**< Valid samples in the ring (all channels). */
    uint32_t matching;     /**< Readable samples matching the channel. */
    uint32_t readable;     /**< Readable samples regardless of channel. */
    uint32_t empty;        /**< Erased, never-written slots. */
    uint32_t unreadable;   /**< Corrupted or unreadable slots (visible gaps). */
    uint32_t unknown_time; /**< Matching samples without a trusted epoch. */
    uint32_t invalid_samples; /**< Matching samples with an invalid value. */
    uint32_t capacity;     /**< Ring capacity in samples. */
    uint32_t evicted;      /**< Samples discarded by ring wrap. */
    uint32_t gaps;         /**< Recorded lost appends/corrupt slots. */
    bool wrapped;          /**< The ring has wrapped at least once. */
    bool ring_exhausted;   /**< Retained window is not full history. */
    bool complete;         /**< Always false for a retained ring. */
} irr_query_coverage_t;

/**
 * @brief Raw range/cursor query.
 *
 * Iterates from @p cursor and returns up to @p out_len samples whose channel
 * matches and whose valid-time epoch is in [start, end). Writes the
 * continuation cursor to @p next_cursor (cursor + samples emitted).
 *
 * @param h            History.
 * @param channel      Channel or @ref IRR_QUERY_CHANNEL_ANY.
 * @param start_epoch  Inclusive start epoch.
 * @param end_epoch    Exclusive end epoch.
 * @param cursor       Starting sample index.
 * @param out          Receives samples.
 * @param out_len      Maximum samples to write.
 * @param next_cursor  Receives the continuation cursor.
 * @return             Number of samples written.
 */
uint32_t irr_query_range(const irr_history_t *h, uint8_t channel,
                         int64_t start_epoch, int64_t end_epoch, uint32_t cursor,
                         irr_history_sample_t *out, uint32_t out_len,
                         uint32_t *next_cursor);

/**
 * @brief Bucket aggregation over [start, end).
 *
 * Writes at most @p out_len buckets; each bucket covers
 * [start + i*bucket_sec, start + (i+1)*bucket_sec). Samples with uncertain time
 * anywhere in the store are counted into @p uncertain and are not bucketed.
 *
 * @param h            History.
 * @param channel      Channel or @ref IRR_QUERY_CHANNEL_ANY.
 * @param start_epoch  Inclusive start epoch.
 * @param end_epoch    Exclusive end epoch.
 * @param bucket_sec   Bucket width in seconds.
 * @param out          Receives buckets.
 * @param out_len      Maximum buckets to write.
 * @param uncertain    Receives the uncertain-time sample count (may be NULL).
 * @return             Number of buckets written.
 */
uint32_t irr_query_aggregate(const irr_history_t *h, uint8_t channel,
                             int64_t start_epoch, int64_t end_epoch,
                             int64_t bucket_sec, irr_query_bucket_t *out,
                             uint32_t out_len, uint32_t *uncertain);

/**
 * @brief Fill typed coverage for a channel over the physical retained ring.
 *
 * Scans at most the ring capacity. @p out is zeroed first. The function never
 * invents history: it reports evictions, corruption and unknown-time samples
 * separately and always leaves @c complete false.
 *
 * @param h        History.
 * @param channel  Channel or @ref IRR_QUERY_CHANNEL_ANY.
 * @param out      Receives coverage counters.
 */
void irr_query_coverage_fill(const irr_history_t *h, uint8_t channel,
                             irr_query_coverage_t *out);

/**
 * @brief Mean of a bucket (integer truncation), or 0 when empty.
 * @param b  Bucket.
 * @return   Mean value.
 */
int32_t irr_query_bucket_mean(const irr_query_bucket_t *b);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_DATA_QUERY_H */
