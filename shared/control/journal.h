#ifndef IRR_SHARED_CONTROL_JOURNAL_H
#define IRR_SHARED_CONTROL_JOURNAL_H

/*
 * Journal framing/storage primitive (GP-11): bounded, media-backed, append-only.
 *
 * Recovery is required before append. Successful append means write, media sync
 * and readback all succeeded. A failed sync may nevertheless have persisted the
 * record; the instance is fenced until recovery, which retains that sequence.
 * Corruption or an unreadable prefix never authorizes erasing evidence or
 * reusing its sequence. Explicit repair/generation handling is separate work.
 * Operation admission, idempotency and dispatch barriers must be implemented by
 * the operation store; a record sequence alone does not provide those semantics.
 * One owner must exclusively serialize all access to the journal region.
 *
 * The region is fixed and linear (no wrap): when it fills, the owner must
 * checkpoint the committed records into a qualified new generation. Reinitializing
 * the struct never formats the medium. Only byte-erasable regions are supported;
 * page/block erase media require a separate layout. Every encoder
 * must define exact offsets/lengths and reject overflow (GP-03 storage budget).
 */

#include <stdbool.h>
#include <stdint.h>

#include "shared/data/media.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IRR_JOURNAL_MAGIC 0xA5C3u

/* Operation/record kinds (typed; the journal is kind-agnostic). */
typedef enum {
    IRR_JOURNAL_KIND_OP_START = 0,
    IRR_JOURNAL_KIND_OP_COMMIT = 1,
    IRR_JOURNAL_KIND_OP_ABORT = 2,
    IRR_JOURNAL_KIND_CHECKPOINT = 3,
    IRR_JOURNAL_KIND_OP_ADMIT = 4,
    IRR_JOURNAL_KIND_OP_DISPATCH_INTENT = 5,
    IRR_JOURNAL_KIND_OP_TERMINAL = 6,
    IRR_JOURNAL_KIND_OP_IDENTITY = 7,
    IRR_JOURNAL_KIND_BOOT_RUN_GUARD = 8,
    IRR_JOURNAL_KIND_MAX = IRR_JOURNAL_KIND_BOOT_RUN_GUARD
} irr_journal_kind_t;

#define IRR_JOURNAL_MAX_PAYLOAD 128u

/* Fixed record framing. */
#define IRR_JOURNAL_HEADER_SIZE 12u /* magic u16 + seq u64 + kind u8 + len u8 */
#define IRR_JOURNAL_CRC_SIZE 3u

typedef enum {
    IRR_JOURNAL_OK = 0,
    IRR_JOURNAL_ERR_ARGUMENT = -1,
    IRR_JOURNAL_ERR_NOT_RECOVERED = -2,
    IRR_JOURNAL_ERR_MEDIA = -3,
    IRR_JOURNAL_ERR_CORRUPT = -4,
    IRR_JOURNAL_ERR_FULL = -5,
    IRR_JOURNAL_ERR_SEQUENCE = -6
} irr_journal_status_t;

typedef struct {
    irr_media_t *media;
    uint32_t base_off;
    uint32_t region_size;
    uint32_t head;       /* next append offset */
    uint64_t next_seq;   /* next record sequence, not an operation-ID allocator */
    uint32_t count;      /* valid records recovered */
    uint32_t torn;       /* torn/invalid tail records seen at recovery */
    bool ready;          /* clean recovery required; false on ambiguous I/O */
    irr_journal_status_t status;
} irr_journal_t;

/* Encode a record into a buffer. Returns the encoded size, or 0 on overflow. */
uint32_t irr_journal_encode(uint8_t *out, uint32_t out_cap, uint64_t seq,
                            uint8_t kind, const uint8_t *payload,
                            uint8_t payload_len);

/* Decode a record. Returns the total record size, or 0 when invalid. */
uint32_t irr_journal_decode(const uint8_t *in, uint32_t in_cap, uint64_t *seq,
                            uint8_t *kind, uint8_t *payload,
                            uint8_t *payload_len);

void irr_journal_init(irr_journal_t *j, irr_media_t *media, uint32_t base_off,
                      uint32_t region_size);

/* Scan the whole region, retaining a valid ordered prefix. Returns its count;
 * ready/status MUST also be checked (zero can mean empty or failed recovery).
 * Corrupt/unreadable media are fenced without modifying stored evidence. */
uint32_t irr_journal_recover(irr_journal_t *j);

/* Append a record, assigning the next sequence and returning it (0 on failure,
 * e.g. full or media error). Check status on failure. Successful record sequence
 * publication follows sync and readback; admission semantics belong to the owner. */
uint64_t irr_journal_append(irr_journal_t *j, uint8_t kind,
                            const uint8_t *payload, uint8_t payload_len);

/* Target self-check. */
int irr_journal_selfcheck(void);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_CONTROL_JOURNAL_H */
