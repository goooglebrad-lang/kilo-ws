#ifndef IRR_SHARED_DATA_MEDIA_H
#define IRR_SHARED_DATA_MEDIA_H

/*
 * Bounded storage-media adapters with error injection (S07).
 *
 * A uniform read/write/erase interface over a backing byte array models four
 * media kinds: NOR flash (erase to 0xFF, program clears bits only), FRAM
 * (byte-writable, no erase), SD (block-aligned overwrite) and MCU internal
 * flash (page erase + clear-bit program). A fault injector can fail any
 * operation that covers a chosen offset, used to verify recovery at every
 * write/commit boundary.
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define IRR_MEDIA_OK 0
#define IRR_MEDIA_ERR_FAULT (-1)
#define IRR_MEDIA_ERR_BOUNDS (-2)
#define IRR_MEDIA_ERR_ALIGN (-3)
#define IRR_MEDIA_ERR_PROGRAM (-4)

#define IRR_FAULT_NONE 0xFFFFFFFFu

typedef enum {
    IRR_MEDIA_NOR = 0,
    IRR_MEDIA_FRAM = 1,
    IRR_MEDIA_SD = 2,
    IRR_MEDIA_MCU_FLASH = 3
} irr_media_kind_t;

typedef struct {
    uint32_t fail_read_off;  /* IRR_FAULT_NONE = no fault */
    uint32_t fail_write_off;
    uint32_t fail_erase_off;
    uint32_t tear_write_after; /* write this many bytes, then fault (torn write) */
    uint32_t faults;           /* count of injected faults */
} irr_fault_injector_t;

typedef struct {
    irr_media_kind_t kind;
    uint8_t *backing;
    uint32_t size;
    uint32_t erase_size; /* bytes per erase/program unit; 1 for FRAM */
    irr_fault_injector_t fault;
} irr_media_t;

void irr_fault_reset(irr_fault_injector_t *f);

void irr_media_init(irr_media_t *m, irr_media_kind_t kind, uint8_t *backing,
                    uint32_t size, uint32_t erase_size);

int irr_media_read(irr_media_t *m, uint32_t off, uint8_t *dst, uint32_t len);
int irr_media_write(irr_media_t *m, uint32_t off, const uint8_t *src, uint32_t len);
int irr_media_erase(irr_media_t *m, uint32_t off, uint32_t len);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_DATA_MEDIA_H */
