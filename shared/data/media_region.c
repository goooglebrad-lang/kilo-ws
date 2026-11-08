/**
 * @file media_region.c
 * @brief Implementation of the borrowed verified-region view (see media_region.h).
 *
 * @req FLS-T-009
 */

#include "media_region.h"

#include <string.h>

static int region_read(void *ctx, uint32_t off, uint8_t *dst, uint32_t len);
static int region_write(void *ctx, uint32_t off, const uint8_t *src, uint32_t len);
static int region_erase(void *ctx, uint32_t off, uint32_t len);
static int region_sync(void *ctx);

static const irr_media_ops_t region_ops = {
    region_read, region_write, region_erase, region_sync
};

/** @brief Initialise a detached region view. */
void irr_media_region_init(irr_media_region_t *r)
{
    if (r != NULL) memset(r, 0, sizeof(*r));
}

/**
 * @brief Compare two region descriptors.
 * @param a  First descriptor.
 * @param b  Second descriptor.
 * @return   true when identical.
 */
static bool region_equal(const irr_layout_region_t *a, const irr_layout_region_t *b)
{
    return a->id == b->id && a->flags == b->flags && a->offset == b->offset &&
           a->length == b->length && a->unit_size == b->unit_size;
}

/** @brief Test whether the view is bound, current and internally consistent. */
bool irr_media_region_valid(const irr_media_region_t *r)
{
    if (r == NULL || !r->bound || r->layout == NULL || r->parent == NULL ||
        !irr_layout_store_ready(r->layout) ||
        r->layout->snapshot.generation != r->generation ||
        r->layout->verification_epoch != r->verification_epoch ||
        r->layout->media != r->parent ||
        r->parent->kind != r->parent_kind || r->parent->size != r->parent_size ||
        r->parent->erase_size != r->parent_erase_size ||
        r->parent->ops != r->parent_ops || r->parent->ctx != r->parent_ctx ||
        r->parent->backing != r->parent_backing ||
        r->parent->incarnation != r->parent_incarnation ||
        r->media.ops != &region_ops || r->media.ctx != r ||
        r->media.kind != r->parent_kind || r->media.size != r->region.length ||
        r->media.erase_size != r->parent_erase_size || r->media.backing != NULL)
        return false;
    irr_layout_region_t current;
    return irr_layout_find(&r->layout->snapshot, r->region.id, &current) &&
           region_equal(&r->region, &current);
}

/** @brief Bind the view to a verified layout region. */
int irr_media_region_bind(irr_media_region_t *r, const irr_layout_store_t *layout,
                           uint16_t region_id)
{
    if (r == NULL || layout == NULL || region_id == 0) return IRR_MEDIA_ERR_ARG;
    if (r->bound) return IRR_MEDIA_ERR_ARG;
    if (!irr_layout_store_ready(layout))
        return IRR_MEDIA_ERR_UNAVAILABLE;
    irr_layout_region_t region;
    if (!irr_layout_find(&layout->snapshot, region_id, &region))
        return IRR_MEDIA_ERR_BOUNDS;
    irr_media_t *parent = layout->media;
    if (region.length == 0 || region.offset > parent->size ||
        region.length > parent->size - region.offset)
        return IRR_MEDIA_ERR_BOUNDS;

    /* Bind in place: the callback context points at the stable caller object,
     * not a temporary candidate copied after initialization. */
    irr_media_t media;
    int status = irr_media_init_backend(&media, parent->kind, &region_ops, r,
                                         region.length, parent->erase_size);
    if (status != IRR_MEDIA_OK) return status;
    r->media = media;
    r->layout = layout;
    r->parent = parent;
    r->parent_ops = parent->ops;
    r->parent_ctx = parent->ctx;
    r->parent_backing = parent->backing;
    r->parent_kind = parent->kind;
    r->parent_size = parent->size;
    r->parent_erase_size = parent->erase_size;
    r->region = region;
    r->generation = layout->snapshot.generation;
    r->verification_epoch = layout->verification_epoch;
    r->parent_incarnation = parent->incarnation;
    r->bound = true;
    return IRR_MEDIA_OK;
}

/**
 * @brief Validate the view and an access against the region bounds.
 * @param r    Region view.
 * @param off  Offset within the region.
 * @param len  Byte count.
 * @return     @ref IRR_MEDIA_OK or an error.
 */
static int check_view(irr_media_region_t *r, uint32_t off, uint32_t len)
{
    if (!irr_media_region_valid(r)) return IRR_MEDIA_ERR_UNAVAILABLE;
    if (off > r->region.length || len > r->region.length - off)
        return IRR_MEDIA_ERR_BOUNDS;
    return IRR_MEDIA_OK;
}

/** @brief Region backend read callback, translated to the parent media. */
static int region_read(void *ctx, uint32_t off, uint8_t *dst, uint32_t len)
{
    irr_media_region_t *r = ctx;
    int status = check_view(r, off, len);
    return status != IRR_MEDIA_OK ? status :
        irr_media_read(r->parent, r->region.offset + off, dst, len);
}

/** @brief Region backend write callback, translated to the parent media. */
static int region_write(void *ctx, uint32_t off, const uint8_t *src, uint32_t len)
{
    irr_media_region_t *r = ctx;
    int status = check_view(r, off, len);
    return status != IRR_MEDIA_OK ? status :
        irr_media_write(r->parent, r->region.offset + off, src, len);
}

/** @brief Region backend erase callback, translated to the parent media. */
static int region_erase(void *ctx, uint32_t off, uint32_t len)
{
    irr_media_region_t *r = ctx;
    int status = check_view(r, off, len);
    return status != IRR_MEDIA_OK ? status :
        irr_media_erase(r->parent, r->region.offset + off, len);
}

/** @brief Region backend sync callback, translated to the parent media. */
static int region_sync(void *ctx)
{
    irr_media_region_t *r = ctx;
    return !irr_media_region_valid(r) ? IRR_MEDIA_ERR_UNAVAILABLE :
        irr_media_sync(r->parent);
}

/** @brief Invalidate the borrowed view without altering parent storage. */
void irr_media_region_close(irr_media_region_t *r)
{
    if (r != NULL) memset(r, 0, sizeof(*r));
}
