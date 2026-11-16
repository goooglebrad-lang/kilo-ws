/**
 * @file sd_file_media.c
 * @brief SD-style bindings share the whole-image host publication protocol.
 * @req SIM-T-009
 * @req FLS-T-001
 */

#include "hal/host/sd_file_media.h"
#include "hal/host/file_media.h"

#include <stddef.h>

void irr_sd_file_media_init(irr_sd_file_media_t *fm, irr_media_t *media,
                            const char *path)
{
    if (fm != NULL) {
        fm->media = media;
        fm->path = path;
    }
}

int irr_sd_file_media_load(irr_sd_file_media_t *fm)
{
    if (fm == NULL) {
        return -1;
    }
    irr_file_media_t image = {fm->media, fm->path};
    return irr_file_media_load(&image);
}

int irr_sd_file_media_save(irr_sd_file_media_t *fm)
{
    if (fm == NULL) {
        return -1;
    }
    irr_file_media_t image = {fm->media, fm->path};
    return irr_file_media_save(&image);
}
