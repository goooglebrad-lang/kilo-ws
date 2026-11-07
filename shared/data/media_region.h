#ifndef IRR_SHARED_DATA_MEDIA_REGION_H
#define IRR_SHARED_DATA_MEDIA_REGION_H

#include "shared/data/layout_manifest.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Bounded borrowed view of one verified manifest region. The view, layout and
 * parent media must stay at stable addresses, exclusively owner-managed. Do not
 * copy an attached view or reinitialize its media while another owner uses it.
 * Reinitializing the layout store, parent backend object or this view also
 * requires all dependents to be stopped and detached first; stable addresses
 * alone do not extend an object lifetime across init/close/rebind.
 * A layout refresh/recovery fence invalidates old views; rebinding is explicit
 * after dependents are stopped, never an implicit re-enable or migration.
 * The view owns no descriptor, memory buffer, storage or actuation authority. */
typedef struct {
    irr_media_t media;
    const irr_layout_store_t *layout;
    irr_media_t *parent;
    const irr_media_ops_t *parent_ops;
    void *parent_ctx;
    uint8_t *parent_backing;
    irr_media_kind_t parent_kind;
    uint32_t parent_size, parent_erase_size;
    irr_layout_region_t region;
    uint64_t generation;
    uint64_t verification_epoch;
    uint64_t parent_incarnation;
    bool bound;
} irr_media_region_t;

void irr_media_region_init(irr_media_region_t *r);
/* Returns media status codes. Failed bind does not change the view. An already
 * bound view cannot be redirected, even after its manifest was refreshed. */
int irr_media_region_bind(irr_media_region_t *r, const irr_layout_store_t *layout,
                           uint16_t region_id);
bool irr_media_region_valid(const irr_media_region_t *r);
/* Invalidates the borrowed view only; does not close/sync/alter parent storage. */
void irr_media_region_close(irr_media_region_t *r);

#ifdef __cplusplus
}
#endif
#endif
