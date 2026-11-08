#ifndef IRR_HAL_HOST_PAGED_FILE_MEDIA_H
#define IRR_HAL_HOST_PAGED_FILE_MEDIA_H

/**
 * @file paged_file_media.h
 * @brief Bounded-memory, file-backed media (GP-10 host backend).
 *
 * @req SIM-T-009
 * @req FLS-T-001
 *
 * Unlike irr_file_media_t, which keeps the whole image in a caller-owned RAM
 * buffer and rewrites it on save, this backend keeps only an open descriptor
 * and performs pread/pwrite directly against the file. The logical geometry is
 * byte-addressable FRAM (erase_size 1), so callers can append records and sync
 * them without a capacity-sized image in RAM.
 *
 * With create=false the file is opened read/write and must be a regular file
 * whose size equals `size` exactly; otherwise the call fails without modifying
 * any bytes. With create=true the file is created with O_CREAT|O_EXCL, filled
 * with 0xFF in bounded chunks, and both the file and its parent directory are
 * synced before the descriptor is published. An existing file is never
 * truncated or overwritten by create=true; a collision is reported as
 * IRR_PAGED_FILE_ERR_EXISTS.
 *
 * Ownership/lifetime:
 *  - irr_paged_file_media_t owns the descriptor and embeds irr_media_t.
 *  - The embedded media borrows a pointer to the containing instance as its
 *    backend context. That instance must stay alive and at a stable address
 *    for as long as media operations are used; copying the struct invalidates
 *    the borrowed pointer.
 *  - A successful open publishes the embedded media. close() closes the
 *    descriptor and invalidates the media (size 0, no ops/context), so later
 *    media calls fail instead of touching a stale descriptor.
 *  - Re-opening an instance that is already open (fd >= 0) is rejected with
 *    IRR_PAGED_FILE_ERR_STATE and leaves the current file and media untouched.
 *
 * No buffer proportional to the media capacity is allocated. Backend I/O uses
 * bounded stack buffers (512 bytes for erase/initialisation chunks). pread,
 * pwrite and fsync retry EINTR; short I/O is reported as failure. sync() calls
 * fsync on the descriptor, so irr_media_sync() is durable at the file layer.
 *
 * irr_paged_file_media_open() returns:
 *   IRR_PAGED_FILE_OK           0  opened successfully; media is usable
 *   IRR_PAGED_FILE_ERR_ARG     -1  NULL pointer or size == 0
 *   IRR_PAGED_FILE_ERR_IO      -2  open/stat/fsync/fill failure
 *   IRR_PAGED_FILE_ERR_SIZE    -3  existing file is not regular or wrong size
 *   IRR_PAGED_FILE_ERR_EXISTS  -4  create=true but the path already exists
 *   IRR_PAGED_FILE_ERR_STATE   -5  instance is already open
 * All failures leave fd == -1 and media invalid, except a rejected re-open,
 * which preserves the existing open state.
 */

#include <stdbool.h>
#include <stdint.h>

#include "shared/data/media.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Open succeeded; media is usable. */
#define IRR_PAGED_FILE_OK 0
/** @brief NULL pointer or size == 0. */
#define IRR_PAGED_FILE_ERR_ARG (-1)
/** @brief open/stat/fsync/fill failure. */
#define IRR_PAGED_FILE_ERR_IO (-2)
/** @brief Existing file is not regular or has the wrong size. */
#define IRR_PAGED_FILE_ERR_SIZE (-3)
/** @brief create=true but the path already exists. */
#define IRR_PAGED_FILE_ERR_EXISTS (-4)
/** @brief Instance is already open. */
#define IRR_PAGED_FILE_ERR_STATE (-5)

/**
 * @brief Paged file media: an open descriptor plus its embedded media.
 *
 * The embedded @ref media borrows a pointer to this containing instance as its
 * backend context, so an instance must stay alive and at a stable address while
 * its media is in use.
 */
typedef struct {
    int fd;              /**< own descriptor, -1 when closed */
    uint32_t size;       /**< declared logical capacity */
    uint64_t incarnation; /**< increases on successful open, retained across close */
    irr_media_t media;   /**< embeds borrowed ops/context after a successful open */
} irr_paged_file_media_t;

/**
 * @brief Initialize an instance before its first open.
 *
 * Sets @c fd = -1, invalidates the embedded media and resets the incarnation.
 * Call once per object lifetime, only with no open file or borrowers. Reopening
 * uses close/open, not init.
 *
 * @param p  Instance to initialize.
 */
void irr_paged_file_media_init(irr_paged_file_media_t *p);

/**
 * @brief Open (or create) the backing file and publish the embedded media.
 *
 * See the file comment for the exact create/collision/size semantics. On
 * success the caller must eventually call irr_paged_file_media_close().
 *
 * @param p       Instance previously initialized.
 * @param path    Backing file path.
 * @param size    Required logical capacity in bytes; must be non-zero.
 * @param create  true to create a new file, false to open an existing one.
 * @return        @ref IRR_PAGED_FILE_OK or a negative @c IRR_PAGED_FILE_ERR_*
 *                code.
 */
int irr_paged_file_media_open(irr_paged_file_media_t *p, const char *path,
                              uint32_t size, bool create);

/**
 * @brief Close the descriptor (if any) and invalidate the embedded media.
 *
 * Idempotent.
 *
 * @param p  Instance to close.
 */
void irr_paged_file_media_close(irr_paged_file_media_t *p);

#ifdef __cplusplus
}
#endif

#endif /* IRR_HAL_HOST_PAGED_FILE_MEDIA_H */
