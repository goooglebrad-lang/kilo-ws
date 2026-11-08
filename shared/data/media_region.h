#ifndef IRR_SHARED_DATA_MEDIA_REGION_H
#define IRR_SHARED_DATA_MEDIA_REGION_H

/**
 * @file media_region.h
 * @brief Bounded borrowed view of one verified layout-manifest region.
 *
 * @req FLS-T-009
 */

#include "shared/data/layout_manifest.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Bounded borrowed view of one verified manifest region.
 *
 * The view, layout and parent media must stay at stable addresses,
 * exclusively owner-managed. Do not copy an attached view or reinitialize its
 * media while another owner uses it. Reinitializing the layout store, parent
 * backend object or this view also requires all dependents to be stopped and
 * detached first; stable addresses alone do not extend an object lifetime
 * across init/close/rebind. A layout refresh/recovery fence invalidates old
 * views; rebinding is explicit after dependents are stopped, never an implicit
 * re-enable or migration. The view owns no descriptor, memory buffer, storage
 * or actuation authority.
 */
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

/**
 * @brief Initialise a detached region view.
 * @param r  Region view.
 */
void irr_media_region_init(irr_media_region_t *r);

/**
 * @brief Bind the view to a verified layout region.
 *
 * Returns media status codes. A failed bind does not change the view. An
 * already bound view cannot be redirected, even after its manifest was
 * refreshed.
 *
 * @param r          Region view.
 * @param layout     Layout store.
 * @param region_id  Region identity.
 * @return           @ref IRR_MEDIA_OK or an error.
 */
int irr_media_region_bind(irr_media_region_t *r, const irr_layout_store_t *layout,
                           uint16_t region_id);

/**
 * @brief Test whether the view is currently bound and valid.
 * @param r  Region view.
 * @return   true when bound.
 */
bool irr_media_region_valid(const irr_media_region_t *r);

/**
 * @brief Invalidate the borrowed view without altering parent storage.
 * @param r  Region view.
 */
void irr_media_region_close(irr_media_region_t *r);

#ifdef __cplusplus
}
#endif
#endif
