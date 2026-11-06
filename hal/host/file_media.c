#define _GNU_SOURCE 1
#include "hal/host/file_media.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define IRR_FILE_TMP_SUFFIX ".tmp"
#define IRR_FILE_PATH_MAX 1024

void irr_file_media_init(irr_file_media_t *fm, irr_media_t *media,
                         const char *path)
{
    fm->media = media;
    fm->path = path;
}

/* Best-effort directory sync so an atomic rename is durable. */
static void fsync_parent_dir(const char *path)
{
    char dir[IRR_FILE_PATH_MAX];
    const char *slash = strrchr(path, '/');
    if (slash == NULL) {
        strcpy(dir, ".");
    } else if (slash == path) {
        strcpy(dir, "/");
    } else {
        size_t n = (size_t)(slash - path);
        if (n >= sizeof(dir)) {
            return;
        }
        memcpy(dir, path, n);
        dir[n] = '\0';
    }
    int dfd = open(dir, O_RDONLY | O_DIRECTORY);
    if (dfd >= 0) {
        (void)fsync(dfd);
        close(dfd);
    }
}

int irr_file_media_load(irr_file_media_t *fm)
{
    FILE *f;
    size_t n;
    uint8_t *tmp;

    if (fm == NULL || fm->media == NULL || fm->path == NULL) {
        return -1;
    }

    f = fopen(fm->path, "rb");
    if (f == NULL) {
        return 1; /* no file yet: caller keeps the erased backing */
    }

    /* Load into a temporary buffer and publish only after a complete,
     * size-correct read, so a short file never partially overwrites the live
     * backing (F19). */
    tmp = (uint8_t *)malloc(fm->media->size);
    if (tmp == NULL) {
        fclose(f);
        return -1;
    }
    n = fread(tmp, 1u, fm->media->size, f);
    if (ferror(f) || n != (size_t)fm->media->size) {
        free(tmp);
        fclose(f);
        return -1; /* truncated or unreadable: torn image */
    }
    fclose(f);

    memcpy(fm->media->backing, tmp, fm->media->size);
    free(tmp);
    return 0;
}

int irr_file_media_save(irr_file_media_t *fm)
{
    FILE *f;
    size_t n;
    char tmp[IRR_FILE_PATH_MAX];

    if (fm == NULL || fm->media == NULL || fm->path == NULL) {
        return -1;
    }
    if (strlen(fm->path) + sizeof(IRR_FILE_TMP_SUFFIX) >= sizeof(tmp)) {
        return -1;
    }
    snprintf(tmp, sizeof(tmp), "%s%s", fm->path, IRR_FILE_TMP_SUFFIX);

    /* Write to a sibling temp file, fsync it, then atomically rename over the
     * target, so a crash never leaves a truncated live image (F19). */
    f = fopen(tmp, "wb");
    if (f == NULL) {
        return -1;
    }
    n = fwrite(fm->media->backing, 1u, fm->media->size, f);
    if (ferror(f) || n != (size_t)fm->media->size) {
        fclose(f);
        remove(tmp);
        return -1;
    }
    if (fflush(f) != 0 || fsync(fileno(f)) != 0) {
        fclose(f);
        remove(tmp);
        return -1;
    }
    if (fclose(f) != 0) {
        remove(tmp);
        return -1;
    }
    if (rename(tmp, fm->path) != 0) {
        remove(tmp);
        return -1;
    }
    fsync_parent_dir(fm->path);
    return 0;
}
