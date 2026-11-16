#ifndef IRR_HAL_HOST_SD_FILE_MEDIA_H
#define IRR_HAL_HOST_SD_FILE_MEDIA_H

/**
 * @file sd_file_media.h
 * @brief File-backed SD-style medium (S39): a large logical SD region for the
 *        long-term history ring on the host.
 *
 * @req SIM-T-009
 * @req FLS-T-001
 *
 * The medium kind is IRR_MEDIA_SD but the host substitute is byte-addressable
 * (erase_size 1) so a history slot can be appended without block emulation.
 * A real SD implementation needs a block-aware history layer; that mapping is
 * documented as a hardware/bring-up follow-up. The file holds the whole
 * backing image so retention survives a process restart.
 */

#include "shared/data/media.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Binding between an in-RAM SD-style region and its backing file.
 *
 * Both pointers are borrowed: the caller owns the media, its backing buffer and
 * the path string, and must keep them valid for the lifetime of this struct.
 */
typedef struct {
    irr_media_t *media; /**< caller-owned region */
    const char *path;
} irr_sd_file_media_t;

/**
 * @brief Bind an SD-style media region to a backing file path.
 *
 * Does not open or touch the file; only stores the borrowed @p media and
 * @p path pointers.
 *
 * @param fm     File-media binding to initialize.
 * @param media  Caller-owned media region.
 * @param path   Borrowed backing file path.
 */
void irr_sd_file_media_init(irr_sd_file_media_t *fm, irr_media_t *media,
                            const char *path);

/**
 * @brief Load the backing file into @c media->backing.
 *
 * Reads exactly @c media->size bytes through a temporary buffer and publishes
 * them only after an exact-length read and successful close, so a short,
 * oversized or unreadable file never partially overwrites the live backing.
 *
 * @param fm  File-media binding initialized with irr_sd_file_media_init().
 * @return    0 on success, 1 on ENOENT (backing left as-is), -1 on
 *            I/O/size error or invalid argument.
 */
int irr_sd_file_media_load(irr_sd_file_media_t *fm);

/**
 * @brief Save @c media->backing to the backing file.
 *
 * Uses the file_media whole-image protocol: unique sibling temporary file,
 * flush, file fsync, close, rename, and required parent open/fsync/close.
 * Failure after rename may leave the new image visible and does not imply
 * rollback. This is not evidence of physical SD power-loss durability.
 *
 * @param fm  File-media binding initialized with irr_sd_file_media_init().
 * @return    0 on success, -1 on I/O/size error or invalid argument. Requires a
 *            nonempty path and nonzero, array-backed media.
 */
int irr_sd_file_media_save(irr_sd_file_media_t *fm);

#ifdef __cplusplus
}
#endif

#endif /* IRR_HAL_HOST_SD_FILE_MEDIA_H */
