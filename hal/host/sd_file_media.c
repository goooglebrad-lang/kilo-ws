#include "hal/host/sd_file_media.h"

#include <stdio.h>

void irr_sd_file_media_init(irr_sd_file_media_t *fm, irr_media_t *media,
                            const char *path)
{
    fm->media = media;
    fm->path = path;
}

int irr_sd_file_media_load(irr_sd_file_media_t *fm)
{
    FILE *f;
    size_t n;

    if (fm == NULL || fm->media == NULL || fm->path == NULL) {
        return -1;
    }
    f = fopen(fm->path, "rb");
    if (f == NULL) {
        return 1;
    }
    n = fread(fm->media->backing, 1u, fm->media->size, f);
    if (ferror(f) || n != (size_t)fm->media->size) {
        fclose(f);
        return -1;
    }
    fclose(f);
    return 0;
}

int irr_sd_file_media_save(irr_sd_file_media_t *fm)
{
    FILE *f;
    size_t n;

    if (fm == NULL || fm->media == NULL || fm->path == NULL) {
        return -1;
    }
    f = fopen(fm->path, "wb");
    if (f == NULL) {
        return -1;
    }
    n = fwrite(fm->media->backing, 1u, fm->media->size, f);
    if (ferror(f) || n != (size_t)fm->media->size) {
        fclose(f);
        return -1;
    }
    return fclose(f) == 0 ? 0 : -1;
}
