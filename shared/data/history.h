#ifndef IRR_SHARED_DATA_HISTORY_H
#define IRR_SHARED_DATA_HISTORY_H

/*
 * Bounded ring history store (S15), shared C11 over the S07 media primitive.
 *
 * A fixed-size ring of telemetry/event/check-run samples persisted to a media
 * region. Each slot is a fixed 24-byte entry with a monotonic sequence number
 * and a CRC24; a torn write or bit rot shows up as a corrupted slot (a visible
 * gap) rather than as fabricated data. When the ring is full, the oldest
 * sample is evicted. Recovery reconstructs the write pointer and the oldest
 * retained sequence from the medium alone, so a reboot or an SD removal leaves
 * bounded, gap-visible partial history.
 *
 * Entry layout (little-endian):
 *   [0..3]   seq (u32)
 *   [4]      channel (u8)
 *   [5]      flags (u8)
 *   [6..13]  ts_epoch (i64)   -- UTC epoch seconds; meaningful iff TIME_VALID
 *   [14..17] value (i32)      -- scaled integer reading
 *   [18..20] CRC24 over bytes [0..18], big-endian
 *   [21..23] reserved (0xFF)
 */

#include <stdbool.h>
#include <stdint.h>

#include "shared/data/media.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IRR_HISTORY_ENTRY_SIZE 24u

#define IRR_HISTORY_FLAG_TIME_VALID 0x01u
#define IRR_HISTORY_FLAG_SAMPLE_VALID 0x02u

#define IRR_HISTORY_OK 0
#define IRR_HISTORY_ERR_MEDIA (-1)
#define IRR_HISTORY_ERR_RANGE (-2)

/* Sample channels; the store is channel-agnostic, this is documentation. */
#define IRR_HISTORY_CH_TELEMETRY 0u
#define IRR_HISTORY_CH_EVENT 1u
#define IRR_HISTORY_CH_CHECKRUN 2u
#define IRR_HISTORY_CH_WATERING 3u

typedef struct {
    uint32_t seq;
    uint8_t channel;
    uint8_t flags;
    int64_t ts_epoch;
    int32_t value;
} irr_history_sample_t;

typedef struct {
    irr_media_t *media;
    uint32_t base_off;
    uint32_t slot_count; /* ring capacity in samples */
    uint32_t head;       /* next write slot */
    uint32_t next_seq;   /* next sequence to assign */
    uint32_t count;      /* valid samples present */
    uint32_t evicted;    /* valid samples discarded by ring wrap */
    uint32_t gaps;       /* corrupted/unreadable slots or lost appends */
    bool wrapped;        /* ring has wrapped at least once (F18) */
} irr_history_t;

void irr_history_init(irr_history_t *h, irr_media_t *media, uint32_t base_off,
                      uint32_t slot_count);

/* Recover the ring from the medium. Returns the valid sample count. */
uint32_t irr_history_recover(irr_history_t *h);

/* Append a sample; assigns the next sequence number. On wrap, evicts oldest. */
int irr_history_append(irr_history_t *h, uint8_t channel, uint8_t flags,
                       int64_t ts_epoch, int32_t value);

/* Read the index-th sample (0 = oldest retained). Returns IRR_HISTORY_OK. */
int irr_history_sample(const irr_history_t *h, uint32_t index,
                       irr_history_sample_t *out);

/* Physical slot holding the oldest retained sample (0 when the ring is empty). */
uint32_t irr_history_oldest_slot(const irr_history_t *h);

/* Read a physical slot by index. Returns IRR_HISTORY_OK for a valid sample,
 * IRR_HISTORY_ERR_MEDIA for a corrupted/unreadable slot, or
 * IRR_HISTORY_ERR_RANGE for an erased (unused) slot. */
int irr_history_read_physical(const irr_history_t *h, uint32_t slot,
                              irr_history_sample_t *out);

uint32_t irr_history_count(const irr_history_t *h);
uint32_t irr_history_capacity(const irr_history_t *h);
uint32_t irr_history_evicted(const irr_history_t *h);
uint32_t irr_history_gaps(const irr_history_t *h);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_DATA_HISTORY_H */
