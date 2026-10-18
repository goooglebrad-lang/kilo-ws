#include "shared/data/media.h"

#include <stdbool.h>
#include <string.h>

void irr_fault_reset(irr_fault_injector_t *f)
{
    f->fail_read_off = IRR_FAULT_NONE;
    f->fail_write_off = IRR_FAULT_NONE;
    f->fail_erase_off = IRR_FAULT_NONE;
    f->tear_write_after = IRR_FAULT_NONE;
    f->faults = 0;
}

void irr_media_init(irr_media_t *m, irr_media_kind_t kind, uint8_t *backing,
                    uint32_t size, uint32_t erase_size)
{
    m->kind = kind;
    m->backing = backing;
    m->size = size;
    m->erase_size = (erase_size == 0u) ? 1u : erase_size;
    irr_fault_reset(&m->fault);
}

/* True when off..off+len spans a configured fault offset. */
static bool fault_covers(uint32_t fail_off, uint32_t off, uint32_t len)
{
    return fail_off != IRR_FAULT_NONE && off <= fail_off && fail_off < off + len;
}

static int check_bounds(const irr_media_t *m, uint32_t off, uint32_t len)
{
    if (len > m->size || off > m->size - len) {
        return IRR_MEDIA_ERR_BOUNDS;
    }
    return IRR_MEDIA_OK;
}

static int check_align(const irr_media_t *m, uint32_t off, uint32_t len)
{
    if (off % m->erase_size != 0u || len % m->erase_size != 0u) {
        return IRR_MEDIA_ERR_ALIGN;
    }
    return IRR_MEDIA_OK;
}

int irr_media_read(irr_media_t *m, uint32_t off, uint8_t *dst, uint32_t len)
{
    int r = check_bounds(m, off, len);
    if (r != IRR_MEDIA_OK) {
        return r;
    }
    if (fault_covers(m->fault.fail_read_off, off, len)) {
        m->fault.fail_read_off = IRR_FAULT_NONE;
        m->fault.faults++;
        return IRR_MEDIA_ERR_FAULT;
    }
    memcpy(dst, &m->backing[off], len);
    return IRR_MEDIA_OK;
}

int irr_media_write(irr_media_t *m, uint32_t off, const uint8_t *src, uint32_t len)
{
    int r = check_bounds(m, off, len);
    if (r != IRR_MEDIA_OK) {
        return r;
    }
    if (fault_covers(m->fault.fail_write_off, off, len)) {
        m->fault.fail_write_off = IRR_FAULT_NONE;
        m->fault.faults++;
        return IRR_MEDIA_ERR_FAULT;
    }

    /* Torn write: write a prefix, then fault before the rest. */
    uint32_t write_len = len;
    bool tear = false;
    if (m->fault.tear_write_after != IRR_FAULT_NONE &&
        m->fault.tear_write_after < len) {
        write_len = m->fault.tear_write_after;
        tear = true;
    }

    if (m->kind == IRR_MEDIA_SD) {
        if (check_align(m, off, len) != IRR_MEDIA_OK) {
            return IRR_MEDIA_ERR_ALIGN;
        }
    }

    for (uint32_t i = 0; i < write_len; i++) {
        uint8_t old = m->backing[off + i];
        switch (m->kind) {
        case IRR_MEDIA_NOR:
        case IRR_MEDIA_MCU_FLASH:
            /* Program may only clear 1 -> 0 bits. */
            if ((src[i] & (uint8_t)~old) != 0u) {
                return IRR_MEDIA_ERR_PROGRAM;
            }
            m->backing[off + i] = (uint8_t)(old & src[i]);
            break;
        case IRR_MEDIA_SD:
        case IRR_MEDIA_FRAM:
        default:
            m->backing[off + i] = src[i];
            break;
        }
    }

    if (tear) {
        m->fault.tear_write_after = IRR_FAULT_NONE;
        m->fault.faults++;
        return IRR_MEDIA_ERR_FAULT;
    }
    return IRR_MEDIA_OK;
}

int irr_media_erase(irr_media_t *m, uint32_t off, uint32_t len)
{
    int r = check_bounds(m, off, len);
    if (r != IRR_MEDIA_OK) {
        return r;
    }
    if (fault_covers(m->fault.fail_erase_off, off, len)) {
        m->fault.fail_erase_off = IRR_FAULT_NONE;
        m->fault.faults++;
        return IRR_MEDIA_ERR_FAULT;
    }
    if (m->kind != IRR_MEDIA_FRAM) {
        r = check_align(m, off, len);
        if (r != IRR_MEDIA_OK) {
            return r;
        }
    }
    memset(&m->backing[off], 0xFF, len);
    return IRR_MEDIA_OK;
}
