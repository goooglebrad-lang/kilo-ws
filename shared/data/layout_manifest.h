#ifndef IRR_SHARED_DATA_LAYOUT_MANIFEST_H
#define IRR_SHARED_DATA_LAYOUT_MANIFEST_H

/**
 * @file layout_manifest.h
 * @brief Two-slot layout manifest describing media partitions and their flags.
 *
 * @req FLS-T-009
 *
 * Schema 1 is a canonical 512-byte record, not a raw C struct: magic ILM1 at
 * 0..3, schema/header-length/count at 4/5/6, reserved zero at 7, generation u64
 * at 8, media kind/size/erase-unit/slot-A/slot-B u32 at 16/20/24/28/32,
 * reserved zero at 36..39, and up to eight 16-byte region descriptors at 40.
 * Descriptor fields are id/flags u16 and offset/length/unit-size u32. Integers
 * are little endian; unused bytes through 508 are zero. CRC-24 at 509..511 is
 * big endian and covers 0..508. Slots must occupy disjoint erase-aligned spans.
 * Slot geometry above 512 bytes (including common 4 KiB flash erase units) is
 * explicitly unsupported. BYTE_JOURNAL requires byte-erasable FRAM semantics.
 * A single instance manages immutable geometry/partitions for one media only;
 * refresh rotates identical layout metadata, not a live layout migration.
 */

#include "shared/data/media.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Fixed manifest slot size in bytes. */
#define IRR_LAYOUT_SLOT_SIZE 512u
/** @brief Maximum region descriptors per manifest. */
#define IRR_LAYOUT_MAX_REGIONS 8u
/** @brief Region flag: essential for operation. */
#define IRR_LAYOUT_ESSENTIAL 1u
/** @brief Region flag: byte-erasable append journal. */
#define IRR_LAYOUT_BYTE_JOURNAL 2u
/** @brief Mask of known region flags. */
#define IRR_LAYOUT_KNOWN_FLAGS 3u
/** @brief Operation succeeded. */
#define IRR_LAYOUT_OK 0
/** @brief No manifest provisioned (EMPTY). */
#define IRR_LAYOUT_EMPTY 1
/** @brief Invalid argument. */
#define IRR_LAYOUT_ERR_ARG (-1)
/** @brief Media I/O error. */
#define IRR_LAYOUT_ERR_IO (-2)
/** @brief Manifest incompatible with the media geometry. */
#define IRR_LAYOUT_ERR_INCOMPATIBLE (-3)
/** @brief Operation not allowed in the current state. */
#define IRR_LAYOUT_ERR_STATE (-4)
/** @brief Compare-and-swap generation mismatch. */
#define IRR_LAYOUT_ERR_CAS (-5)
/** @brief Generation space exhausted. */
#define IRR_LAYOUT_ERR_EXHAUSTED (-6)

/** @brief One manifest region descriptor. */
typedef struct {
    uint16_t id, flags;         /**< Region ID and flags. */
    uint32_t offset, length, unit_size; /**< Placement and erase unit. */
} irr_layout_region_t;

/** @brief Decoded manifest snapshot. */
typedef struct {
    bool valid, ready;          /**< Snapshot is valid / authoritative. */
    uint64_t generation;        /**< Manifest generation. */
    irr_media_kind_t media_kind;/**< Media kind. */
    uint32_t media_size, erase_size, slot_a, slot_b; /**< Media geometry. */
    uint8_t count;              /**< Region descriptor count. */
    irr_layout_region_t regions[IRR_LAYOUT_MAX_REGIONS]; /**< Regions. */
} irr_layout_snapshot_t;

/** @brief Caller-owned scratch for encode/decode. */
typedef struct { uint8_t a[512], b[512]; } irr_layout_workspace_t;

/** @brief Layout manifest store state. */
typedef struct {
    irr_media_t *media;         /**< Borrowed media; one serialized owner. */
    irr_layout_snapshot_t snapshot; /**< Active snapshot. */
    uint32_t slot_a, slot_b;    /**< Manifest slot offsets. */
    int active_slot;            /**< Active slot index. */
    bool write_fenced, provision_allowed; /**< Mutation fences. */
    uint64_t verification_epoch;/**< View-invalidation epoch. */
    const irr_media_ops_t *identity_ops; /**< Captured backend identity. */
    void *identity_ctx;         /**< Captured backend context. */
    uint8_t *identity_backing;  /**< Captured backing array. */
    irr_media_kind_t identity_kind; /**< Captured media kind. */
    uint32_t identity_size, identity_erase_size; /**< Captured geometry. */
    uint64_t identity_incarnation; /**< Captured backend incarnation. */
} irr_layout_store_t;

/** @brief Readiness summary by essential/optional region availability. */
typedef struct {
    bool essential_ready, optional_ready; /**< Ready per class. */
    uint8_t missing_essential, missing_optional; /**< Missing counts. */
} irr_layout_readiness_t;

/**
 * @brief Begin a new owner lifetime for a manifest store.
 *
 * All existing dependent region views and stores must be closed/detached
 * before reinitializing this object. Recovery/refresh within one lifetime
 * invalidates views by @c verification_epoch.
 *
 * @param s       Store.
 * @param media   Borrowed media.
 * @param slot_a  First slot offset.
 * @param slot_b  Second slot offset.
 * @return        @ref IRR_LAYOUT_OK or an error.
 */
int irr_layout_store_init(irr_layout_store_t *s, irr_media_t *media,
                          uint32_t slot_a, uint32_t slot_b);

/**
 * @brief Test whether the store is ready.
 * @param s  Store.
 * @return   true when recovered and usable.
 */
bool irr_layout_store_ready(const irr_layout_store_t *s);

/**
 * @brief Recover the manifest from its two slots.
 * @param s  Store.
 * @param w  Caller scratch.
 * @return   @ref IRR_LAYOUT_OK, @ref IRR_LAYOUT_EMPTY or an error.
 */
int irr_layout_recover(irr_layout_store_t *s, irr_layout_workspace_t *workspace);

/**
 * @brief Explicitly provision a manifest after an EMPTY recovery.
 * @param s               Store.
 * @param regions         Region descriptors.
 * @param count           Descriptor count.
 * @param workspace       Caller scratch.
 * @param outgeneration   Receives the new generation (may be NULL).
 * @return                @ref IRR_LAYOUT_OK or an error.
 */
int irr_layout_provision(irr_layout_store_t *s, const irr_layout_region_t *regions,
                         uint8_t count, irr_layout_workspace_t *workspace,
                         uint64_t *outgeneration);

/**
 * @brief Re-read and verify the manifest using a generation CAS.
 * @param s                   Store.
 * @param expectedgeneration  Expected current generation.
 * @param workspace           Caller scratch.
 * @param outgeneration       Receives the new generation (may be NULL).
 * @return                    @ref IRR_LAYOUT_OK or an error.
 */
int irr_layout_refresh(irr_layout_store_t *s, uint64_t expectedgeneration,
                       irr_layout_workspace_t *workspace, uint64_t *outgeneration);

/**
 * @brief Find a region descriptor by ID.
 * @param snapshot   Manifest snapshot.
 * @param id         Region ID.
 * @param outregion  Receives the descriptor.
 * @return           true when found.
 */
bool irr_layout_find(const irr_layout_snapshot_t *snapshot, uint16_t id,
                     irr_layout_region_t *outregion);

/**
 * @brief Summarise essential/optional readiness.
 *
 * The workspace must be exclusive caller scratch, not an alias of storage or
 * the store/snapshot. @p available_bitmask refers to canonical (ID-sorted)
 * indices and must represent validated region owners, not merely successful
 * view binding. Optional readiness does not gate essential readiness; neither
 * grants arming. Provisioning is explicit after EMPTY recovery only; recovery
 * never formats. Any ambiguous mutation fences retries until explicit
 * recovery. An error may still leave a newer complete record durable; output
 * generation is unchanged. Existing dependent views require rebinding after
 * each verification epoch.
 *
 * @param v          Manifest snapshot.
 * @param available  Bitmask of available canonical regions.
 * @param out        Receives the readiness summary.
 * @return                  @ref IRR_LAYOUT_OK or an error.
 */
int irr_layout_readiness(const irr_layout_snapshot_t *snapshot, uint8_t available_bitmask,
                          irr_layout_readiness_t *out);
#ifdef __cplusplus
}
#endif
#endif
