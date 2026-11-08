#ifndef IRR_SHARED_DATA_HISTORY_H
#define IRR_SHARED_DATA_HISTORY_H

/**
 * @file history.h
 * @brief Bounded ring history store (S15), shared C11 over the S07 media
 *        primitive.
 *
 * @req FLS-T-008
 *
 * A fixed-size ring of telemetry/event/check-run samples persisted to a media
 * region. Each slot is a fixed 24-byte entry with a monotonic sequence number
 * and a CRC-24; a torn write or bit rot shows up as a corrupted slot (a visible
 * gap) rather than as fabricated data. When the ring is full, the oldest sample
 * is evicted. Recovery reconstructs the write pointer and the oldest retained
 * sequence from the medium alone, so a reboot or an SD removal leaves bounded,
 * gap-visible partial history.
 *
 * Entry layout (little-endian):
 * - [0..3] seq (u32)
 * - [4] channel (u8)
 * - [5] flags (u8)
 * - [6..13] ts_epoch (i64) - UTC epoch seconds; meaningful iff TIME_VALID
 * - [14..17] value (i32) - scaled integer reading
 * - [18..20] CRC-24 over bytes [0..18], big-endian
 * - [21..23] reserved (0xFF)
 */

#include <stdbool.h>
#include <stdint.h>

#include "shared/data/media.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Encoded history entry size in bytes. */
#define IRR_HISTORY_ENTRY_SIZE 24u

/** @brief Flag: the epoch timestamp is valid. */
#define IRR_HISTORY_FLAG_TIME_VALID 0x01u
/** @brief Flag: the sample value is valid. */
#define IRR_HISTORY_FLAG_SAMPLE_VALID 0x02u

/** @brief Operation succeeded. */
#define IRR_HISTORY_OK 0
/** @brief Media I/O or corrupt-slot error. */
#define IRR_HISTORY_ERR_MEDIA (-1)
/** @brief Slot index out of range or slot unused. */
#define IRR_HISTORY_ERR_RANGE (-2)

/* Sample channels; the store is channel-agnostic, this is documentation. */
/** @brief Telemetry samples. */
#define IRR_HISTORY_CH_TELEMETRY 0u
/** @brief Event samples. */
#define IRR_HISTORY_CH_EVENT 1u
/** @brief Check-run samples. */
#define IRR_HISTORY_CH_CHECKRUN 2u
/** @brief Watering samples. */
#define IRR_HISTORY_CH_WATERING 3u

/** @brief One decoded history sample. */
typedef struct {
    uint32_t seq;    /**< Monotonic sample sequence. */
    uint8_t channel; /**< Sample channel. */
    uint8_t flags;   /**< IRR_HISTORY_FLAG_* bits. */
    int64_t ts_epoch;/**< UTC epoch seconds, valid when TIME_VALID. */
    int32_t value;   /**< Scaled integer reading. */
} irr_history_sample_t;

/** @brief Ring history state. */
typedef struct {
    irr_media_t *media;  /**< Backing media. */
    uint32_t base_off;   /**< Ring region start. */
    uint32_t slot_count; /**< Ring capacity in samples. */
    uint32_t head;       /**< Next write slot. */
    uint32_t next_seq;   /**< Next sequence to assign. */
    uint32_t count;      /**< Valid samples present. */
    uint32_t evicted;    /**< Valid samples discarded by ring wrap. */
    uint32_t gaps;       /**< Corrupted/unreadable slots or lost appends. */
    bool wrapped;        /**< Ring has wrapped at least once (F18). */
} irr_history_t;

/**
 * @brief Bind a history ring to a media region.
 * @param h           History.
 * @param media       Backing media.
 * @param base_off    Region start offset.
 * @param slot_count  Ring capacity in samples.
 */
void irr_history_init(irr_history_t *h, irr_media_t *media, uint32_t base_off,
                      uint32_t slot_count);

/**
 * @brief Recover the ring from the medium.
 * @param h  History.
 * @return   Valid sample count.
 */
uint32_t irr_history_recover(irr_history_t *h);

/**
 * @brief Append a sample, assigning the next sequence.
 *
 * On wrap, the oldest sample is evicted.
 *
 * @param h        History.
 * @param channel  Sample channel.
 * @param flags    IRR_HISTORY_FLAG_* bits.
 * @param ts_epoch UTC epoch seconds.
 * @param value    Scaled value.
 * @return         @ref IRR_HISTORY_OK or an error.
 */
int irr_history_append(irr_history_t *h, uint8_t channel, uint8_t flags,
                       int64_t ts_epoch, int32_t value);

/**
 * @brief Read the index-th sample (0 = oldest retained).
 * @param h      History.
 * @param index  Sample index.
 * @param out    Receives the sample.
 * @return       @ref IRR_HISTORY_OK or an error.
 */
int irr_history_sample(const irr_history_t *h, uint32_t index,
                       irr_history_sample_t *out);

/**
 * @brief Physical slot holding the oldest retained sample.
 * @param h  History.
 * @return   Slot index (0 when empty).
 */
uint32_t irr_history_oldest_slot(const irr_history_t *h);

/**
 * @brief Read a physical slot.
 *
 * Returns @ref IRR_HISTORY_OK for a valid sample, @ref IRR_HISTORY_ERR_MEDIA
 * for a corrupted/unreadable slot, and @ref IRR_HISTORY_ERR_RANGE for an erased
 * (unused) slot.
 *
 * @param h     History.
 * @param slot  Physical slot index.
 * @param out   Receives the sample.
 * @return      @ref IRR_HISTORY_OK or an error.
 */
int irr_history_read_physical(const irr_history_t *h, uint32_t slot,
                              irr_history_sample_t *out);

/**
 * @brief Number of valid retained samples.
 * @param h  History.
 * @return   Sample count.
 */
uint32_t irr_history_count(const irr_history_t *h);

/**
 * @brief Ring capacity in samples.
 * @param h  History.
 * @return   Capacity.
 */
uint32_t irr_history_capacity(const irr_history_t *h);

/**
 * @brief Number of samples evicted by ring wrap.
 * @param h  History.
 * @return   Evicted count.
 */
uint32_t irr_history_evicted(const irr_history_t *h);

/**
 * @brief Number of corrupted/unreadable slots or lost appends.
 * @param h  History.
 * @return   Gap count.
 */
uint32_t irr_history_gaps(const irr_history_t *h);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_DATA_HISTORY_H */
