#ifndef IRR_SHARED_DATA_LAYOUT_MANIFEST_H
#define IRR_SHARED_DATA_LAYOUT_MANIFEST_H

#include "shared/data/media.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define IRR_LAYOUT_SLOT_SIZE 512u
#define IRR_LAYOUT_MAX_REGIONS 8u
#define IRR_LAYOUT_ESSENTIAL 1u
#define IRR_LAYOUT_BYTE_JOURNAL 2u
#define IRR_LAYOUT_KNOWN_FLAGS 3u
#define IRR_LAYOUT_OK 0
#define IRR_LAYOUT_EMPTY 1
#define IRR_LAYOUT_ERR_ARG (-1)
#define IRR_LAYOUT_ERR_IO (-2)
#define IRR_LAYOUT_ERR_INCOMPATIBLE (-3)
#define IRR_LAYOUT_ERR_STATE (-4)
#define IRR_LAYOUT_ERR_CAS (-5)
#define IRR_LAYOUT_ERR_EXHAUSTED (-6)

/* Schema 1 is a canonical 512-byte record, not a raw C struct: magic ILM1 at
 * 0..3, schema/header-length/count at 4/5/6, reserved zero at 7, generation u64
 * at 8, media kind/size/erase-unit/slot-A/slot-B u32 at 16/20/24/28/32,
 * reserved zero at 36..39, and up to eight 16-byte region descriptors at 40.
 * Descriptor fields are id/flags u16 and offset/length/unit-size u32. Integers
 * are little endian; unused bytes through 508 are zero. CRC24 at 509..511 is
 * big endian and covers 0..508. Slots must occupy disjoint erase-aligned spans.
 * Slot geometry >512 bytes (including common 4KiB flash erase units) is
 * explicitly unsupported. BYTE_JOURNAL requires byte-erasable FRAM semantics.
 * A single instance manages immutable geometry/partitions for one media only;
 * refresh rotates identical layout metadata, not a live layout migration. */

typedef struct {
    uint16_t id, flags;
    uint32_t offset, length, unit_size;
} irr_layout_region_t;

typedef struct {
    bool valid, ready;
    uint64_t generation;
    irr_media_kind_t media_kind;
    uint32_t media_size, erase_size, slot_a, slot_b;
    uint8_t count;
    irr_layout_region_t regions[IRR_LAYOUT_MAX_REGIONS];
} irr_layout_snapshot_t;

typedef struct { uint8_t a[512], b[512]; } irr_layout_workspace_t;
typedef struct {
    irr_media_t *media; /* borrowed; one serialized owner */
    irr_layout_snapshot_t snapshot;
    uint32_t slot_a, slot_b;
    int active_slot;
    bool write_fenced, provision_allowed;
    uint64_t verification_epoch;
    const irr_media_ops_t *identity_ops;
    void *identity_ctx;
    uint8_t *identity_backing;
    irr_media_kind_t identity_kind;
    uint32_t identity_size, identity_erase_size;
    uint64_t identity_incarnation;
} irr_layout_store_t;
typedef struct {
    bool essential_ready, optional_ready;
    uint8_t missing_essential, missing_optional;
} irr_layout_readiness_t;

/* Initialization begins a new owner lifetime. All existing dependent region
 * views and stores must be closed/detached before reinitializing this object.
 * Recovery/refresh within one lifetime invalidates views by verification_epoch. */
int irr_layout_store_init(irr_layout_store_t *s, irr_media_t *media,
                          uint32_t slot_a, uint32_t slot_b);
bool irr_layout_store_ready(const irr_layout_store_t *s);
int irr_layout_recover(irr_layout_store_t *s, irr_layout_workspace_t *workspace);
int irr_layout_provision(irr_layout_store_t *s, const irr_layout_region_t *regions,
                         uint8_t count, irr_layout_workspace_t *workspace,
                         uint64_t *outgeneration);
int irr_layout_refresh(irr_layout_store_t *s, uint64_t expectedgeneration,
                       irr_layout_workspace_t *workspace, uint64_t *outgeneration);
bool irr_layout_find(const irr_layout_snapshot_t *snapshot, uint16_t id,
                     irr_layout_region_t *outregion);
int irr_layout_readiness(const irr_layout_snapshot_t *snapshot, uint8_t available_bitmask,
                          irr_layout_readiness_t *out);

/* Workspace must be exclusive caller scratch, not an alias of storage or the
 * store/snapshot. available_bitmask refers to canonical (ID-sorted) indices and
 * must represent validated region owners, not merely successful view binding.
 * Optional readiness does not gate essential readiness; neither grants arming.
 * Provisioning is explicit after EMPTY recovery only; recovery never formats.
 * Any ambiguous mutation fences retries until explicit recovery. An error may
 * still leave a newer complete record durable; output generation is unchanged.
 * Existing dependent views require rebinding after each verification epoch. */

/* CRC detects damage, not rollback or authenticity. Layout changes require
 * external migration. Valid redundant generations may differ by at most one. */
#ifdef __cplusplus
}
#endif
#endif
