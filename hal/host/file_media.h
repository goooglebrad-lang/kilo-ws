#ifndef IRR_HAL_HOST_FILE_MEDIA_H
#define IRR_HAL_HOST_FILE_MEDIA_H

/*
 * File-backed storage media (S32): "files instead of flash".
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

typedef struct {
    irr_media_t *media;   /* already init'ed with a backing buffer + size */
    const char *path;     /* backing file */
} irr_file_media_t;

void irr_file_media_init(irr_file_media_t *fm, irr_media_t *media,
                         const char *path);

/* Load the file into media->backing (size bytes). Returns 0 on success, 1 when
 * no file exists (backing left as-is), -1 on I/O/size error. */
int irr_file_media_load(irr_file_media_t *fm);

/* Save media->backing (size bytes) to the file. Returns 0 on success, -1 on
 * I/O error. */
int irr_file_media_save(irr_file_media_t *fm);

#ifdef __cplusplus
}
#endif

#endif /* IRR_HAL_HOST_FILE_MEDIA_H */
