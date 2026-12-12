#ifndef IRR_SHARED_CONTROL_JOURNAL_H
#define IRR_SHARED_CONTROL_JOURNAL_H

/**
 * @file journal.h
 * @brief Journal framing/storage primitive (GP-11): bounded, media-backed,
 *        append-only.
 *
 * @req SYS-T-003
 * @req SYS-T-005
 * @req FLS-T-010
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
 * checkpoint the committed records into a qualified new generation.
 * Reinitializing the struct never formats the medium. Only byte-erasable regions
 * are supported; page/block erase media require a separate layout. Every encoder
 * must define exact offsets/lengths and reject overflow (GP-03 storage budget).
 */

#include <stdbool.h>
#include <stdint.h>

#include "shared/data/media.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Record magic value identifying a journal frame. */
#define IRR_JOURNAL_MAGIC 0xA5C3u

/** @brief Operation/record kinds (typed; the journal itself is kind-agnostic). */
typedef enum {
    IRR_JOURNAL_KIND_OP_START = 0,           /**< Operation started. */
    IRR_JOURNAL_KIND_OP_COMMIT = 1,          /**< Operation committed. */
    IRR_JOURNAL_KIND_OP_ABORT = 2,           /**< Operation aborted. */
    IRR_JOURNAL_KIND_CHECKPOINT = 3,         /**< Checkpoint marker. */
    IRR_JOURNAL_KIND_OP_ADMIT = 4,           /**< Operation admitted. */
    IRR_JOURNAL_KIND_OP_DISPATCH_INTENT = 5, /**< Dispatch intent recorded. */
    IRR_JOURNAL_KIND_OP_TERMINAL = 6,        /**< Terminal outcome recorded. */
    IRR_JOURNAL_KIND_OP_IDENTITY = 7,        /**< Operation identity record. */
    IRR_JOURNAL_KIND_BOOT_RUN_GUARD = 8,     /**< Boot/run guard record. */
    IRR_JOURNAL_KIND_OP_POLICY = 9,          /**< Owner-validated durable policy evidence. */
    IRR_JOURNAL_KIND_OP_BUDGET = 10,         /**< Atomic shared water ledger configuration/events. */
    IRR_JOURNAL_KIND_CLEAN_CLOSE = 11,       /**< Qualified clean run checkpoint. */
    IRR_JOURNAL_KIND_MONOTONIC_RUN_REVOKE = 12, /**< Durable safety revocation. */
    IRR_JOURNAL_KIND_RUN_RECOVER = 13,       /**< Explicit idle recovery, never enable. */
    IRR_JOURNAL_KIND_CONFIG_REBIND = 14,     /**< Prepared/committed exact configuration binding. */
    IRR_JOURNAL_KIND_CONFIG_TXN_STAGE = 15,  /**< Staged whole-configuration replace frame. */
    IRR_JOURNAL_KIND_CONFIG_TXN_COMMIT = 16, /**< Atomic whole-configuration transaction commit. */
    IRR_JOURNAL_KIND_FAULT_ACK = 17,         /**< Durable informational fault acknowledgement. */
    IRR_JOURNAL_KIND_FAULT_ACK_CLEAR = 18,   /**< Remove a durable fault acknowledgement. */
    IRR_JOURNAL_KIND_CANONICAL_EVENT = 19,   /**< Durable canonical timeline event (WUI-20). */
    IRR_JOURNAL_KIND_CALIBRATION = 20,       /**< Versioned per-sensor soil calibration (WUI-13). */
    IRR_JOURNAL_KIND_MAX = IRR_JOURNAL_KIND_CALIBRATION /**< Highest kind. */
} irr_journal_kind_t;

/** @brief Maximum payload bytes in one record. */
#define IRR_JOURNAL_MAX_PAYLOAD 160u

/** @brief Fixed record header size: magic u16 + seq u64 + kind u8 + len u8. */
#define IRR_JOURNAL_HEADER_SIZE 12u
/** @brief CRC-24 trailer size. */
#define IRR_JOURNAL_CRC_SIZE 3u

/** @brief Journal operation result codes. */
typedef enum {
    IRR_JOURNAL_OK = 0,              /**< Success. */
    IRR_JOURNAL_ERR_ARGUMENT = -1,   /**< Invalid argument. */
    IRR_JOURNAL_ERR_NOT_RECOVERED = -2, /**< Recovery has not completed. */
    IRR_JOURNAL_ERR_MEDIA = -3,      /**< Media I/O failure. */
    IRR_JOURNAL_ERR_CORRUPT = -4,    /**< Corrupt record or region. */
    IRR_JOURNAL_ERR_FULL = -5,       /**< Region is full. */
    IRR_JOURNAL_ERR_SEQUENCE = -6    /**< Out-of-order sequence detected. */
} irr_journal_status_t;

/** @brief Journal instance bound to a fixed media region. */
typedef struct {
    irr_media_t *media;          /**< Backing media. */
    uint32_t base_off;           /**< Region start offset. */
    uint32_t region_size;        /**< Region size in bytes. */
    uint32_t head;               /**< Next append offset. */
    uint64_t next_seq;           /**< Next record sequence (not an operation ID). */
    uint32_t count;              /**< Valid records recovered. */
    uint32_t torn;               /**< Torn/invalid tail records seen at recovery. */
    bool ready;                  /**< Clean recovery completed. */
    irr_journal_status_t status; /**< Last operation status. */
} irr_journal_t;

/**
 * @brief Encode a record into a buffer.
 * @param out          Destination buffer.
 * @param out_cap      Destination capacity.
 * @param seq          Record sequence.
 * @param kind         Record kind.
 * @param payload      Payload bytes (may be NULL when @p payload_len is 0).
 * @param payload_len  Payload length.
 * @return             Encoded size, or 0 on overflow/invalid input.
 */
uint32_t irr_journal_encode(uint8_t *out, uint32_t out_cap, uint64_t seq,
                            uint8_t kind, const uint8_t *payload,
                            uint8_t payload_len);

/**
 * @brief Decode a record.
 * @param in          Encoded record.
 * @param in_cap      Available bytes.
 * @param seq         Receives the record sequence.
 * @param kind        Receives the record kind.
 * @param payload     Receives the payload bytes.
 * @param payload_len Receives the payload length.
 * @return            Total record size, or 0 when invalid.
 */
uint32_t irr_journal_decode(const uint8_t *in, uint32_t in_cap, uint64_t *seq,
                            uint8_t *kind, uint8_t *payload,
                            uint8_t *payload_len);

/**
 * @brief Bind a journal to a media region.
 * @param j            Journal instance.
 * @param media        Backing media.
 * @param base_off     Region start offset.
 * @param region_size  Region size in bytes.
 */
void irr_journal_init(irr_journal_t *j, irr_media_t *media, uint32_t base_off,
                      uint32_t region_size);

/**
 * @brief Scan the whole region, retaining a valid ordered prefix.
 *
 * Returns its count; ready/status MUST also be checked (zero can mean empty or
 * failed recovery). Corrupt/unreadable media are fenced without modifying
 * stored evidence.
 *
 * @param j  Journal instance.
 * @return   Number of valid records recovered.
 */
uint32_t irr_journal_recover(irr_journal_t *j);

/**
 * @brief Append a record, assigning the next sequence.
 *
 * Check status on failure. Successful record sequence publication follows sync
 * and readback; admission semantics belong to the owner.
 *
 * @param j            Journal instance.
 * @param kind         Record kind.
 * @param payload      Payload bytes (may be NULL when @p payload_len is 0).
 * @param payload_len  Payload length.
 * @return             Assigned sequence, or 0 on failure (full or media error).
 */
uint64_t irr_journal_append(irr_journal_t *j, uint8_t kind,
                            const uint8_t *payload, uint8_t payload_len);

/**
 * @brief Target self-check.
 * @return 0 on success, nonzero on failure.
 */
int irr_journal_selfcheck(void);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_CONTROL_JOURNAL_H */
