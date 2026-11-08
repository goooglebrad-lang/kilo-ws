/**
 * @file sd_file_media.c
 * @brief Implementation of the file-backed SD-style medium (see
 *        sd_file_media.h).
 * @req SIM-T-009
 * @req FLS-T-001
 */

#define _GNU_SOURCE 1
#include "hal/host/sd_file_media.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define IRR_SD_FILE_TMP_SUFFIX ".tmp"
#define IRR_SD_FILE_PATH_MAX 1024

/**
 * @brief Bind an SD-style media region to a backing file path.
 */
void irr_sd_file_media_init(irr_sd_file_media_t *fm, irr_media_t *media,
                            const char *path)
{
    fm->media = media;
    fm->path = path;
}

/**
 * @brief Best-effort sync of the directory containing @p path.
 *
 * Makes an atomic rename durable; failures are ignored.
 *
 * @param path  File whose parent directory should be synced.
 */
static void fsync_parent_dir(const char *path)
{
    char dir[IRR_SD_FILE_PATH_MAX];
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

/**
 * @brief Load the backing file into @c media->backing.
 *
 * @note Reads through a temporary buffer and publishes only a complete,
 *       size-correct image, so a short file never partially overwrites the live
 *       backing.
 */
int irr_sd_file_media_load(irr_sd_file_media_t *fm)
{
    FILE *f;
    size_t n;
    uint8_t *tmp;

    if (fm == NULL || fm->media == NULL || fm->path == NULL) {
        return -1;
    }
    f = fopen(fm->path, "rb");
    if (f == NULL) {
        return 1;
    }
    tmp = (uint8_t *)malloc(fm->media->size);
    if (tmp == NULL) {
        fclose(f);
        return -1;
    }
    n = fread(tmp, 1u, fm->media->size, f);
    if (ferror(f) || n != (size_t)fm->media->size) {
        free(tmp);
        fclose(f);
        return -1;
    }
    fclose(f);
    memcpy(fm->media->backing, tmp, fm->media->size);
    free(tmp);
    return 0;
}

/**
 * @brief Save @c media->backing to the backing file.
 *
 * @note Writes a sibling temp file, fsyncs it, renames it atomically over the
 *       target and syncs the parent directory, so a crash never leaves a
 *       truncated live image.
 */
int irr_sd_file_media_save(irr_sd_file_media_t *fm)
{
    FILE *f;
    size_t n;
    char tmp[IRR_SD_FILE_PATH_MAX];

    if (fm == NULL || fm->media == NULL || fm->path == NULL) {
        return -1;
    }
    if (strlen(fm->path) + sizeof(IRR_SD_FILE_TMP_SUFFIX) >= sizeof(tmp)) {
        return -1;
    }
    snprintf(tmp, sizeof(tmp), "%s%s", fm->path, IRR_SD_FILE_TMP_SUFFIX);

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
