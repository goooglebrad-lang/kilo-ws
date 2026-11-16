#ifndef IRR_HAL_HOST_FILE_MEDIA_H
#define IRR_HAL_HOST_FILE_MEDIA_H

/**
 * @file file_media.h
 * @brief File-backed host storage media (S32): "files instead of flash".
 *
 * @req SIM-T-009
 * @req FLS-T-001
 *
 * Wraps an `irr_media_t` (whose backing buffer is owned by the caller) with a
 * POSIX file so the WC config/history/update stack can be loaded at startup and
 * saved after commit, surviving process restarts on the host. Target builds
 * keep using real NOR/FRAM flash; this adapter is host-only.
 */

#include "shared/data/media.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Binding between an in-RAM media region and its backing file.
 *
 * Both pointers are borrowed: the caller owns the media, its backing buffer and
 * the path string, and must keep them valid for the lifetime of this struct.
 */
typedef struct {
    irr_media_t *media;   /**< already init'ed with a backing buffer + size */
    const char *path;     /**< backing file */
} irr_file_media_t;

/**
 * @brief Bind a media region to a backing file path.
 *
 * Does not open or touch the file; only stores the borrowed @p media and
 * @p path pointers.
 *
 * @param fm     File-media binding to initialize.
 * @param media  Caller-owned media with a backing buffer and size.
 * @param path   Borrowed backing file path.
 */
void irr_file_media_init(irr_file_media_t *fm, irr_media_t *media,
                         const char *path);

/**
 * @brief Load the backing file into @c media->backing.
 *
 * Reads exactly @c media->size bytes through a temporary buffer and publishes
 * them only after an exact-length read and successful close, so a short,
 * oversized or unreadable file never partially overwrites the live backing.
 *
 * @param fm  File-media binding initialized with irr_file_media_init().
 * @return    0 on success, 1 on ENOENT (backing left as-is), -1 on
 *            I/O/size error or invalid argument.
 *
 * @note The no-file case (return 1) is not an error; the caller keeps the
 *       existing backing unchanged.
 */
int irr_file_media_load(irr_file_media_t *fm);

/**
 * @brief Save @c media->backing to the backing file.
 *
 * Writes a unique sibling temporary file, flushes and fsyncs it, closes it,
 * renames it over the target, then opens, fsyncs and closes the parent directory.
 * Every required barrier must succeed. A failure after rename returns -1 but
 * may leave the new image visible; callers must not assume rollback. Concurrent
 * saves use independent temporary files; the last rename wins. This host
 * protocol is not evidence of physical target power-loss durability.
 *
 * @param fm  File-media binding initialized with irr_file_media_init().
 * @return    0 on success, -1 on I/O/size error or invalid argument. The binding
 *            requires a nonempty path and nonzero, array-backed media.
 */
int irr_file_media_save(irr_file_media_t *fm);

#ifdef __cplusplus
}
#endif

#endif /* IRR_HAL_HOST_FILE_MEDIA_H */
