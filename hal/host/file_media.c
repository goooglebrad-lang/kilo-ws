#include "hal/host/file_media.h"

#include <stdio.h>

void irr_file_media_init(irr_file_media_t *fm, irr_media_t *media,
                         const char *path)
{
    fm->media = media;
    fm->path = path;
}

int irr_file_media_load(irr_file_media_t *fm)
{
    FILE *f;
    size_t n;

    if (fm == NULL || fm->media == NULL || fm->path == NULL) {
        return -1;
    }

    f = fopen(fm->path, "rb");
    if (f == NULL) {
        return 1; /* no file yet: caller keeps the erased backing */
    }

    n = fread(fm->media->backing, 1u, fm->media->size, f);
    if (ferror(f) || n != (size_t)fm->media->size) {
        fclose(f);
        return -1; /* truncated or unreadable: torn image */
    }

    fclose(f);
    return 0;
}

int irr_file_media_save(irr_file_media_t *fm)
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

    if (fclose(f) != 0) {
        return -1;
    }
    return 0;
}
