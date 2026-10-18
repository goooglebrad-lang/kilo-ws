#ifndef IRR_SHARED_DATA_APPEND_LOG_H
#define IRR_SHARED_DATA_APPEND_LOG_H

/*
 * Append/recovery primitive for operation claims, counters and audit events
 * (S07). A bounded linear log of fixed-size entries; high-level history and
 * query services build on this at S15.
 *
 * Entry layout (little-endian):
 *   [0..3]   id (u32)
 *   [4]      kind (u8)
 *   [5]      data length (u8)
 *   [6..13]  data[8]
 *   [14..16] CRC24 over bytes [0..14]
 */

#include <stddef.h>
#include <stdint.h>

#include "shared/data/media.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IRR_LOG_ENTRY_DATA 8u
#define IRR_LOG_ENTRY_SIZE 17u

typedef struct {
    uint32_t id;
    uint8_t kind;
    uint8_t data[IRR_LOG_ENTRY_DATA];
    uint8_t len;
} irr_log_entry_t;

typedef struct {
    irr_media_t *media;
    uint32_t base_off;
    uint32_t slot_count;
    uint32_t head;    /* next free slot */
    uint32_t next_id; /* next entry id */
    uint32_t count;   /* valid entries recovered */
} irr_append_log_t;

void irr_append_log_init(irr_append_log_t *log, irr_media_t *media,
                         uint32_t base_off, uint32_t slot_count);

/* Recover: scan the log, keep the leading contiguous valid run and discard a
 * torn tail. Returns the number of valid entries. */
uint32_t irr_append_log_recover(irr_append_log_t *log);

/* Append an entry. Returns 0 on success, negative on full or media error. */
int irr_append_log_append(irr_append_log_t *log, uint8_t kind, const uint8_t *data,
                          uint8_t len);

/* Read the index-th entry (0-based). Returns 0 on success. */
int irr_append_log_read(const irr_append_log_t *log, uint32_t index,
                        irr_log_entry_t *out);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_DATA_APPEND_LOG_H */
