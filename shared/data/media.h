#ifndef IRR_SHARED_DATA_MEDIA_H
#define IRR_SHARED_DATA_MEDIA_H

/*
 * Bounded storage-media adapters with error injection (S07).
 *
 * A uniform read/write/erase/sync interface models four media kinds: NOR flash
 * (erase to 0xFF, program clears bits only), FRAM (byte-writable, no erase),
 * SD (block-aligned overwrite) and MCU internal flash (page erase + clear-bit
 * program).
 *
 * Two backing modes are supported:
 *
 *  - A byte array owned by the caller, configured with irr_media_init(). The
 *    adapter implements the programming physics for that array and models
 *    sync as a synchronous success.
 *  - A portable callback backend, configured with irr_media_init_backend().
 *    The wrapper validates bounds, alignment and fault injection, while the
 *    backend is responsible for the actual programming physics and for making
 *    sync durable. A backend without a sync callback is reported as
 *    unavailable by irr_media_sync(); the wrapper never fabricates durability.
 *
 * The media stores a borrowed pointer to the ops table and a borrowed opaque
 * context. Both must remain valid for as long as the media object is used
 * (or until it is re-initialised); the media does not copy, own or free them.
 * Backends that can reopen a handle at the same address may publish a checked
 * nonzero incarnation stamp. Initializers set it to zero (unspecified). It is
 * only a process-local lifetime discriminator, never persistent identity or
 * anti-rollback authority. Reinitializing a borrowed media object remains invalid.
 *
 * A fault injector can fail any operation that covers a chosen offset, and can
 * inject a torn write or a one-shot sync failure. These are used to verify
 * recovery at every write/commit boundary.
 */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define IRR_MEDIA_OK 0
#define IRR_MEDIA_ERR_FAULT (-1)
#define IRR_MEDIA_ERR_BOUNDS (-2)
#define IRR_MEDIA_ERR_ALIGN (-3)
#define IRR_MEDIA_ERR_PROGRAM (-4)
#define IRR_MEDIA_ERR_ARG (-5)         /* invalid argument or media state */
#define IRR_MEDIA_ERR_UNAVAILABLE (-6) /* backend lacks the requested operation */

#define IRR_FAULT_NONE 0xFFFFFFFFu

typedef enum {
    IRR_MEDIA_NOR = 0,
    IRR_MEDIA_FRAM = 1,
    IRR_MEDIA_SD = 2,
    IRR_MEDIA_MCU_FLASH = 3
} irr_media_kind_t;

/*
 * Portable backend operations. Each callback returns IRR_MEDIA_OK on success
 * or a negative error code; a non-zero result is propagated unchanged to the
 * caller. sync may be NULL when the backend cannot guarantee durability.
 */
typedef struct {
    int (*read)(void *ctx, uint32_t off, uint8_t *dst, uint32_t len);
    int (*write)(void *ctx, uint32_t off, const uint8_t *src, uint32_t len);
    int (*erase)(void *ctx, uint32_t off, uint32_t len);
    int (*sync)(void *ctx);
} irr_media_ops_t;

typedef struct {
    uint32_t fail_read_off;  /* IRR_FAULT_NONE = no fault */
    uint32_t fail_write_off;
    uint32_t fail_erase_off;
    uint32_t tear_write_after; /* write this many bytes, then fault (torn write) */
    uint32_t faults;           /* count of injected faults */
    bool fail_sync;            /* one-shot sync failure */
} irr_fault_injector_t;

typedef struct {
    irr_media_kind_t kind;
    uint8_t *backing; /* caller-owned array when ops is NULL */
    uint32_t size;
    uint32_t erase_size; /* bytes per erase/program unit; 1 for FRAM */
    irr_fault_injector_t fault;
    const irr_media_ops_t *ops; /* borrowed; NULL selects the array backend */
    void *ctx;                  /* borrowed opaque backend context */
    uint64_t incarnation;       /* optional backend lifetime stamp, never a boot/authority ID */
} irr_media_t;

void irr_fault_reset(irr_fault_injector_t *f);

/* Configure the caller-owned array backend. Invalid geometry is normalised
 * exactly as before: erase_size 0 becomes 1. */
void irr_media_init(irr_media_t *m, irr_media_kind_t kind, uint8_t *backing,
                    uint32_t size, uint32_t erase_size);

/*
 * Configure a borrowed callback backend. Validates m, ops, the read/write/erase
 * callbacks, ctx, the kind, a non-zero size and an erase_size that is non-zero
 * and divides size. On failure returns IRR_MEDIA_ERR_ARG and leaves *m
 * untouched; on success returns IRR_MEDIA_OK. sync is optional.
 */
int irr_media_init_backend(irr_media_t *m, irr_media_kind_t kind,
                           const irr_media_ops_t *ops, void *ctx,
                           uint32_t size, uint32_t erase_size);

int irr_media_read(irr_media_t *m, uint32_t off, uint8_t *dst, uint32_t len);
int irr_media_write(irr_media_t *m, uint32_t off, const uint8_t *src, uint32_t len);
int irr_media_erase(irr_media_t *m, uint32_t off, uint32_t len);

/*
 * Flush pending writes. The array backend succeeds synchronously. A callback
 * backend without sync returns IRR_MEDIA_ERR_UNAVAILABLE. A configured
 * fail_sync fault is one-shot, is consumed before the backend call and
 * returns IRR_MEDIA_ERR_FAULT.
 */
int irr_media_sync(irr_media_t *m);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_DATA_MEDIA_H */
