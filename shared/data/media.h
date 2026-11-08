#ifndef IRR_SHARED_DATA_MEDIA_H
#define IRR_SHARED_DATA_MEDIA_H

/**
 * @file media.h
 * @brief Bounded storage-media adapters with error injection (S07).
 *
 * @req FLS-T-001
 *
 * A uniform read/write/erase/sync interface models four media kinds: NOR flash
 * (erase to 0xFF, program clears bits only), FRAM (byte-writable, no erase),
 * SD (block-aligned overwrite) and MCU internal flash (page erase + clear-bit
 * program).
 *
 * Two backing modes are supported:
 *
 * - A byte array owned by the caller, configured with irr_media_init(). The
 *   adapter implements the programming physics for that array and models sync
 *   as a synchronous success.
 * - A portable callback backend, configured with irr_media_init_backend(). The
 *   wrapper validates bounds, alignment and fault injection, while the backend
 *   is responsible for the actual programming physics and for making sync
 *   durable. A backend without a sync callback is reported as unavailable by
 *   irr_media_sync(); the wrapper never fabricates durability.
 *
 * The media stores a borrowed pointer to the ops table and a borrowed opaque
 * context. Both must remain valid for as long as the media object is used (or
 * until it is re-initialised); the media does not copy, own or free them.
 * Backends that can reopen a handle at the same address may publish a checked
 * nonzero incarnation stamp. Initializers set it to zero (unspecified). It is
 * only a process-local lifetime discriminator, never persistent identity or
 * anti-rollback authority. Reinitializing a borrowed media object remains
 * invalid.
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

/** @brief Operation succeeded. */
#define IRR_MEDIA_OK 0
/** @brief Injected fault. */
#define IRR_MEDIA_ERR_FAULT (-1)
/** @brief Access outside the media bounds. */
#define IRR_MEDIA_ERR_BOUNDS (-2)
/** @brief Access violates erase/program alignment. */
#define IRR_MEDIA_ERR_ALIGN (-3)
/** @brief Programming physics rejected the write. */
#define IRR_MEDIA_ERR_PROGRAM (-4)
/** @brief Invalid argument or media state. */
#define IRR_MEDIA_ERR_ARG (-5)
/** @brief Backend lacks the requested operation. */
#define IRR_MEDIA_ERR_UNAVAILABLE (-6)

/** @brief Fault-injector offset sentinel meaning "no fault". */
#define IRR_FAULT_NONE 0xFFFFFFFFu

/** @brief Modelled storage media kinds. */
typedef enum {
    IRR_MEDIA_NOR = 0,       /**< NOR flash: erase to 0xFF, clear-bit program. */
    IRR_MEDIA_FRAM = 1,      /**< FRAM: byte-writable, no erase. */
    IRR_MEDIA_SD = 2,        /**< SD card: block-aligned overwrite. */
    IRR_MEDIA_MCU_FLASH = 3  /**< MCU flash: page erase + clear-bit program. */
} irr_media_kind_t;

/**
 * @brief Portable backend operations.
 *
 * Each callback returns @ref IRR_MEDIA_OK on success or a negative error code;
 * a non-zero result is propagated unchanged to the caller. @c sync may be NULL
 * when the backend cannot guarantee durability.
 */
typedef struct {
    int (*read)(void *ctx, uint32_t off, uint8_t *dst, uint32_t len); /**< Read bytes. */
    int (*write)(void *ctx, uint32_t off, const uint8_t *src, uint32_t len); /**< Write bytes. */
    int (*erase)(void *ctx, uint32_t off, uint32_t len); /**< Erase a range. */
    int (*sync)(void *ctx); /**< Make prior writes durable (optional). */
} irr_media_ops_t;

/** @brief Per-operation fault injection configuration. */
typedef struct {
    uint32_t fail_read_off;   /**< Fail reads covering this offset (IRR_FAULT_NONE = off). */
    uint32_t fail_write_off;  /**< Fail writes covering this offset. */
    uint32_t fail_erase_off;  /**< Fail erases covering this offset. */
    uint32_t tear_write_after;/**< Write this many bytes then fault (torn write). */
    uint32_t faults;          /**< Count of injected faults. */
    bool fail_sync;           /**< One-shot sync failure. */
} irr_fault_injector_t;

/** @brief A configured media adapter. */
typedef struct {
    irr_media_kind_t kind;      /**< Media kind. */
    uint8_t *backing;           /**< Caller-owned array when @ref ops is NULL. */
    uint32_t size;              /**< Media size in bytes. */
    uint32_t erase_size;        /**< Bytes per erase/program unit; 1 for FRAM. */
    irr_fault_injector_t fault; /**< Fault injection. */
    const irr_media_ops_t *ops; /**< Borrowed backend ops; NULL selects the array. */
    void *ctx;                  /**< Borrowed opaque backend context. */
    uint64_t incarnation;       /**< Optional backend lifetime stamp; never authority. */
} irr_media_t;

/**
 * @brief Clear all fault injection.
 * @param f  Fault injector.
 */
void irr_fault_reset(irr_fault_injector_t *f);

/**
 * @brief Configure the caller-owned array backend.
 *
 * Invalid geometry is normalised: an @c erase_size of 0 becomes 1.
 *
 * @param m           Media.
 * @param kind        Media kind.
 * @param backing     Caller-owned backing array.
 * @param size        Array size in bytes.
 * @param erase_size  Erase unit in bytes.
 */
void irr_media_init(irr_media_t *m, irr_media_kind_t kind, uint8_t *backing,
                    uint32_t size, uint32_t erase_size);

/**
 * @brief Configure a borrowed callback backend.
 *
 * Validates @p m, @p ops, the read/write/erase callbacks, @p ctx, the kind, a
 * non-zero size and an erase_size that is non-zero and divides size. On failure
 * returns @ref IRR_MEDIA_ERR_ARG and leaves @p m untouched; on success returns
 * @ref IRR_MEDIA_OK. @c sync is optional.
 *
 * @param m           Media.
 * @param kind        Media kind.
 * @param ops         Borrowed backend operations.
 * @param ctx         Borrowed backend context.
 * @param size        Media size in bytes.
 * @param erase_size  Erase unit in bytes.
 * @return            @ref IRR_MEDIA_OK or an error.
 */
int irr_media_init_backend(irr_media_t *m, irr_media_kind_t kind,
                           const irr_media_ops_t *ops, void *ctx,
                           uint32_t size, uint32_t erase_size);

/**
 * @brief Read bytes from the media.
 * @param m    Media.
 * @param off  Byte offset.
 * @param dst  Destination buffer.
 * @param len  Byte count.
 * @return     @ref IRR_MEDIA_OK or an error.
 */
int irr_media_read(irr_media_t *m, uint32_t off, uint8_t *dst, uint32_t len);

/**
 * @brief Write bytes to the media.
 * @param m    Media.
 * @param off  Byte offset.
 * @param src  Source bytes.
 * @param len  Byte count.
 * @return     @ref IRR_MEDIA_OK or an error.
 */
int irr_media_write(irr_media_t *m, uint32_t off, const uint8_t *src, uint32_t len);

/**
 * @brief Erase a media range.
 * @param m    Media.
 * @param off  Byte offset.
 * @param len  Byte count.
 * @return     @ref IRR_MEDIA_OK or an error.
 */
int irr_media_erase(irr_media_t *m, uint32_t off, uint32_t len);

/**
 * @brief Flush pending writes.
 *
 * The array backend succeeds synchronously. A callback backend without sync
 * returns @ref IRR_MEDIA_ERR_UNAVAILABLE. A configured @c fail_sync fault is
 * one-shot, is consumed before the backend call and returns
 * @ref IRR_MEDIA_ERR_FAULT.
 *
 * @param m  Media.
 * @return   @ref IRR_MEDIA_OK or an error.
 */
int irr_media_sync(irr_media_t *m);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_DATA_MEDIA_H */
