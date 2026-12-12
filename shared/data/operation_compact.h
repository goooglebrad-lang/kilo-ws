#ifndef IRR_SHARED_DATA_OPERATION_COMPACT_H
#define IRR_SHARED_DATA_OPERATION_COMPACT_H

#include "shared/data/operation_store.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IRR_OPERATION_COMPACT_MAX_ZONES 36u

typedef struct {
    irr_zone_id_t zone_id;
    uint64_t latest_seq;
} irr_operation_compact_policy_t;

typedef struct {
    irr_media_t *media;
    uint32_t base_off;
    uint32_t region_size;
} irr_operation_compact_region_t;

typedef struct {
    irr_operation_store_t *source_store;
    irr_operation_store_t *destination_store;
    irr_operation_budget_t *source_budget;
    irr_operation_budget_t *destination_budget;
    irr_operation_compact_policy_t *policies;
    uint32_t policy_capacity; /* 1..36 entries, caller-owned throughout export. */
} irr_operation_compact_workspace_t;

/* Validate the latest eligible CLOSED checkpoint against trusted configuration,
 * qualification and the retained final policy projection. Read-only, no live
 * ownership or policy apply=true; historical CLOSE records are not callbacks.
 * Required for CLOSED/nonrevoked exports, on both independently recovered stores.
 */
typedef bool (*irr_operation_compact_checkpoint_fn)(void *ctx,
    const irr_operation_store_t *store);

typedef struct {
    irr_operation_compact_region_t source;
    irr_operation_compact_region_t destination;
    irr_operation_store_identity_t expected_identity;
    bool require_budget;
    bool source_offline_exclusive;
    bool destination_explicit_blank;
    /* Required for opaque wrappers; caller must prove physical non-aliasing
     * (e.g. actual open file descriptor device/inode), not just different paths.
     * Recognizable typed-media/backing/context aliases are always refused. */
    bool physically_disjoint;
    /* Explicit approval that the supplied strict codec implements complete
     * per-zone V1/80-byte replacement snapshots, not incremental events. */
    bool policy_v1_approved;
    irr_operation_store_policy_fn policy_codec;
    void *policy_ctx;
    irr_operation_compact_workspace_t workspace;
    irr_operation_compact_checkpoint_fn checkpoint_codec;
    void *checkpoint_ctx;
    /* V2/98-byte per-zone replacement snapshots include exact recurrence. */
    bool policy_v2_approved;
    /* V3/105-byte per-zone replacement snapshots bind all normalized starts. */
    bool policy_v3_approved;
} irr_operation_compact_request_t;

typedef struct {
    uint32_t source_bytes;
    uint32_t destination_bytes;
    uint32_t source_records;
    uint32_t destination_records;
    uint32_t removed_policy_records;
    uint32_t reclaimed_bytes;
    irr_operation_id_t high_water_id;
    irr_operation_id_t next_id;
    uint64_t run_guard_id;
    irr_operation_store_run_state_t run_state; /* Cold eligibility, never ownership. */
    bool verified;
} irr_operation_compact_summary_t;

typedef enum {
    IRR_OPERATION_COMPACT_OK = 0,
    IRR_OPERATION_COMPACT_ERR_ARGUMENT = -1,
    IRR_OPERATION_COMPACT_ERR_ALIAS = -2,
    IRR_OPERATION_COMPACT_ERR_SOURCE = -3,
    IRR_OPERATION_COMPACT_ERR_DESTINATION = -4,
    IRR_OPERATION_COMPACT_ERR_POLICY = -5,
    IRR_OPERATION_COMPACT_ERR_LIMIT = -6,
    IRR_OPERATION_COMPACT_ERR_IO = -7,
    IRR_OPERATION_COMPACT_ERR_VERIFY = -8
} irr_operation_compact_status_t;

/* Offline export only. Never adopts ownership, clears recovery, erases source,
 * expires history, or publishes a generation. Full source validation precedes
 * any destination mutation. On failure destination is unpublishable and summary
 * is unchanged. Scratch objects are overwritten; no live store may be supplied.
 * Neither media context may point inside a scratch object or the summary.
 * Codec is invoked only with apply=false and must have no side effects.
 * Success may reclaim zero bytes; mandatory retained history can still fill up.
 */
irr_operation_compact_status_t irr_operation_compact_export(
    const irr_operation_compact_request_t *request,
    irr_operation_compact_summary_t *summary);

#ifdef __cplusplus
}
#endif
#endif
