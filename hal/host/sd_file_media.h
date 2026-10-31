#ifndef IRR_HAL_HOST_SD_FILE_MEDIA_H
#define IRR_HAL_HOST_SD_FILE_MEDIA_H

/*
 * File-backed SD-style medium (S39): a large logical SD region for the
 * long-term history ring on the host.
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

typedef struct {
    irr_media_t *media; /* caller-owned region */
    const char *path;
} irr_sd_file_media_t;

void irr_sd_file_media_init(irr_sd_file_media_t *fm, irr_media_t *media,
                            const char *path);

/* Load the file into media->backing. Returns 0 on success, 1 when no file
 * exists (backing left erased), -1 on I/O/size error. */
int irr_sd_file_media_load(irr_sd_file_media_t *fm);

/* Save media->backing to the file. Returns 0 on success, -1 on I/O error. */
int irr_sd_file_media_save(irr_sd_file_media_t *fm);

#ifdef __cplusplus
}
#endif

#endif /* IRR_HAL_HOST_SD_FILE_MEDIA_H */
