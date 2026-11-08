/**
 * @file paged_file_media.c
 * @brief Implementation of the bounded-memory file-backed media (see
 *        paged_file_media.h).
 * @req SIM-T-009
 * @req FLS-T-001
 */

#define _POSIX_C_SOURCE 200809L

#include "hal/host/paged_file_media.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#define PAGED_CHUNK_SIZE 512u
#define PAGED_DIR_PATH_MAX 4096u

/**
 * @brief Reset an instance to the closed state with invalid media.
 * @param p  Instance to invalidate.
 */
static void paged_invalidate(irr_paged_file_media_t *p)
{
    p->fd = -1;
    p->size = 0u;
    memset(&p->media, 0, sizeof(p->media));
}

/**
 * @brief pread() that retries on EINTR.
 * @param fd   Open descriptor.
 * @param buf  Destination buffer.
 * @param len  Byte count.
 * @param off  File offset.
 * @return     Bytes read, or a negative error.
 */
static ssize_t pread_retry(int fd, void *buf, size_t len, off_t off)
{
    for (;;) {
        ssize_t n = pread(fd, buf, len, off);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        return n;
    }
}

/**
 * @brief pwrite() that retries on EINTR.
 * @param fd   Open descriptor.
 * @param buf  Source buffer.
 * @param len  Byte count.
 * @param off  File offset.
 * @return     Bytes written, or a negative error.
 */
static ssize_t pwrite_retry(int fd, const void *buf, size_t len, off_t off)
{
    for (;;) {
        ssize_t n = pwrite(fd, buf, len, off);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        return n;
    }
}

/**
 * @brief fsync() that retries on EINTR.
 * @param fd  Open descriptor.
 * @return    0 on success, -1 on error.
 */
static int fsync_retry(int fd)
{
    int r;
    do {
        r = fsync(fd);
    } while (r != 0 && errno == EINTR);
    return r;
}

/**
 * @brief Fill a byte range with 0xFF in bounded chunks.
 *
 * Models the erased state without allocating a range-sized buffer.
 *
 * @param fd   Open descriptor.
 * @param off  Starting offset.
 * @param len  Byte count.
 * @return     0 on success, -1 on short write or error.
 */
static int fill_ff(int fd, uint32_t off, uint32_t len)
{
    uint8_t ff[PAGED_CHUNK_SIZE];

    memset(ff, 0xFF, sizeof(ff));
    while (len != 0u) {
        uint32_t chunk = len < PAGED_CHUNK_SIZE ? len : PAGED_CHUNK_SIZE;
        ssize_t n = pwrite_retry(fd, ff, (size_t)chunk, (off_t)off);
        if (n < 0 || (size_t)n != (size_t)chunk) {
            return -1;
        }
        off += chunk;
        len -= chunk;
    }
    return 0;
}

/**
 * @brief Sync the directory containing @p path.
 *
 * Makes a create/rename durable; retries EINTR.
 *
 * @param path  File whose parent directory should be synced.
 * @return      0 on success, -1 on error.
 */
static int sync_parent_dir(const char *path)
{
    char dir[PAGED_DIR_PATH_MAX];
    const char *slash = strrchr(path, '/');

    if (slash == NULL) {
        dir[0] = '.';
        dir[1] = '\0';
    } else if (slash == path) {
        dir[0] = '/';
        dir[1] = '\0';
    } else {
        size_t n = (size_t)(slash - path);
        if (n >= sizeof(dir)) {
            return -1;
        }
        memcpy(dir, path, n);
        dir[n] = '\0';
    }

    int dfd;
    do {
        dfd = open(dir, O_RDONLY | O_DIRECTORY);
    } while (dfd < 0 && errno == EINTR);
    if (dfd < 0) {
        return -1;
    }

    int r = fsync_retry(dfd);
    int saved = errno;
    (void)close(dfd);
    errno = saved;
    return r == 0 ? 0 : -1;
}

/**
 * @brief Media read callback backed by pread().
 * @param ctx  @ref irr_paged_file_media_t instance.
 * @param off  Byte offset.
 * @param dst  Destination buffer.
 * @param len  Byte count.
 * @return     @ref IRR_MEDIA_OK or a media error.
 */
static int paged_read(void *ctx, uint32_t off, uint8_t *dst, uint32_t len)
{
    irr_paged_file_media_t *p = (irr_paged_file_media_t *)ctx;

    if (p == NULL || p->fd < 0 || (len != 0u && dst == NULL)) {
        return IRR_MEDIA_ERR_ARG;
    }
    if (len == 0u) {
        return IRR_MEDIA_OK;
    }

    ssize_t n = pread_retry(p->fd, dst, (size_t)len, (off_t)off);
    if (n < 0 || (size_t)n != (size_t)len) {
        return IRR_MEDIA_ERR_FAULT;
    }
    return IRR_MEDIA_OK;
}

/**
 * @brief Media write callback backed by pwrite().
 * @param ctx  @ref irr_paged_file_media_t instance.
 * @param off  Byte offset.
 * @param src  Source buffer.
 * @param len  Byte count.
 * @return     @ref IRR_MEDIA_OK or a media error.
 */
static int paged_write(void *ctx, uint32_t off, const uint8_t *src, uint32_t len)
{
    irr_paged_file_media_t *p = (irr_paged_file_media_t *)ctx;

    if (p == NULL || p->fd < 0 || (len != 0u && src == NULL)) {
        return IRR_MEDIA_ERR_ARG;
    }
    if (len == 0u) {
        return IRR_MEDIA_OK;
    }

    ssize_t n = pwrite_retry(p->fd, src, (size_t)len, (off_t)off);
    if (n < 0 || (size_t)n != (size_t)len) {
        return IRR_MEDIA_ERR_FAULT;
    }
    return IRR_MEDIA_OK;
}

/**
 * @brief Media erase callback that fills the range with 0xFF.
 * @param ctx  @ref irr_paged_file_media_t instance.
 * @param off  Byte offset.
 * @param len  Byte count.
 * @return     @ref IRR_MEDIA_OK or a media error.
 */
static int paged_erase(void *ctx, uint32_t off, uint32_t len)
{
    irr_paged_file_media_t *p = (irr_paged_file_media_t *)ctx;

    if (p == NULL || p->fd < 0) {
        return IRR_MEDIA_ERR_ARG;
    }
    if (len == 0u) {
        return IRR_MEDIA_OK;
    }
    if (fill_ff(p->fd, off, len) != 0) {
        return IRR_MEDIA_ERR_FAULT;
    }
    return IRR_MEDIA_OK;
}

/**
 * @brief Media sync callback backed by fsync().
 * @param ctx  @ref irr_paged_file_media_t instance.
 * @return     @ref IRR_MEDIA_OK or a media error.
 */
static int paged_sync(void *ctx)
{
    irr_paged_file_media_t *p = (irr_paged_file_media_t *)ctx;

    if (p == NULL || p->fd < 0) {
        return IRR_MEDIA_ERR_ARG;
    }
    return fsync_retry(p->fd) == 0 ? IRR_MEDIA_OK : IRR_MEDIA_ERR_FAULT;
}

/** @brief Backend operations table for the paged file media. */
static const irr_media_ops_t PAGED_OPS = {
    paged_read,
    paged_write,
    paged_erase,
    paged_sync,
};

/**
 * @brief Initialize an instance before its first open.
 */
void irr_paged_file_media_init(irr_paged_file_media_t *p)
{
    if (p == NULL) {
        return;
    }
    paged_invalidate(p);
    p->incarnation = 0;
}

/**
 * @brief Open (or create) the backing file and publish the embedded media.
 *                code.
 *
 * @note A rejected re-open leaves the existing open file and media untouched;
 *       every other failure leaves @c fd == -1 and the media invalid.
 */
int irr_paged_file_media_open(irr_paged_file_media_t *p, const char *path,
                              uint32_t size, bool create)
{
    if (p == NULL || path == NULL || size == 0u) {
        return IRR_PAGED_FILE_ERR_ARG;
    }
    if (p->fd >= 0 || p->incarnation >= UINT64_MAX - 1u) {
        return IRR_PAGED_FILE_ERR_STATE;
    }

    int fd = -1;

    if (create) {
        do {
            fd = open(path, O_RDWR | O_CREAT | O_EXCL, 0600);
        } while (fd < 0 && errno == EINTR);
        if (fd < 0) {
            return errno == EEXIST ? IRR_PAGED_FILE_ERR_EXISTS
                                   : IRR_PAGED_FILE_ERR_IO;
        }

        /* Initialise the whole logical capacity, but never allocate a buffer
         * proportional to it. */
        if (fill_ff(fd, 0u, size) != 0 || fsync_retry(fd) != 0) {
            int saved = errno;
            (void)close(fd);
            (void)unlink(path);
            errno = saved;
            return IRR_PAGED_FILE_ERR_IO;
        }
        if (sync_parent_dir(path) != 0) {
            int saved = errno;
            (void)close(fd);
            (void)unlink(path);
            (void)sync_parent_dir(path);
            errno = saved;
            return IRR_PAGED_FILE_ERR_IO;
        }
    } else {
        do {
            fd = open(path, O_RDWR);
        } while (fd < 0 && errno == EINTR);
        if (fd < 0) {
            return IRR_PAGED_FILE_ERR_IO;
        }

        struct stat st;
        if (fstat(fd, &st) != 0) {
            (void)close(fd);
            return IRR_PAGED_FILE_ERR_IO;
        }
        if (!S_ISREG(st.st_mode) || st.st_size < 0 ||
            (uint64_t)st.st_size != (uint64_t)size) {
            (void)close(fd);
            return IRR_PAGED_FILE_ERR_SIZE;
        }
    }

    if (irr_media_init_backend(&p->media, IRR_MEDIA_FRAM, &PAGED_OPS, p, size,
                               1u) != IRR_MEDIA_OK) {
        (void)close(fd);
        if (create) {
            (void)unlink(path);
            (void)sync_parent_dir(path);
        }
        paged_invalidate(p);
        return IRR_PAGED_FILE_ERR_ARG;
    }

    p->fd = fd;
    p->size = size;
    p->media.incarnation = ++p->incarnation;
    return IRR_PAGED_FILE_OK;
}

/**
 * @brief Close the descriptor (if any) and invalidate the embedded media.
 */
void irr_paged_file_media_close(irr_paged_file_media_t *p)
{
    if (p == NULL) {
        return;
    }
    if (p->fd >= 0) {
        (void)close(p->fd);
    }
    paged_invalidate(p);
}
