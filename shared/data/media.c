/**
 * @file media.c
 * @brief Implementation of the storage-media adapters (see media.h).
 *
 * @req FLS-T-001
 */

#include "shared/data/media.h"

#include <stdbool.h>
#include <string.h>

/** @brief Clear all fault injection. */
void irr_fault_reset(irr_fault_injector_t *f)
{
    f->fail_read_off = IRR_FAULT_NONE;
    f->fail_write_off = IRR_FAULT_NONE;
    f->fail_erase_off = IRR_FAULT_NONE;
    f->tear_write_after = IRR_FAULT_NONE;
    f->faults = 0;
    f->fail_sync = false;
}

/** @brief Configure the caller-owned array backend. */
void irr_media_init(irr_media_t *m, irr_media_kind_t kind, uint8_t *backing,
                    uint32_t size, uint32_t erase_size)
{
    if (m == NULL) {
        return;
    }
    m->kind = kind;
    m->backing = backing;
    m->size = size;
    m->erase_size = (erase_size == 0u) ? 1u : erase_size;
    irr_fault_reset(&m->fault);
    m->ops = NULL;
    m->ctx = NULL;
    m->incarnation = 0;
}

/**
 * @brief Test whether a media kind is defined.
 * @param kind  Media kind.
 * @return      true when defined.
 */
static bool kind_valid(irr_media_kind_t kind)
{
    switch (kind) {
    case IRR_MEDIA_NOR:
    case IRR_MEDIA_FRAM:
    case IRR_MEDIA_SD:
    case IRR_MEDIA_MCU_FLASH:
        return true;
    default:
        return false;
    }
}

/**
 * @brief Validate media kind and erase geometry.
 * @param kind        Media kind.
 * @param size        Media size.
 * @param erase_size  Erase unit.
 * @return            @ref IRR_MEDIA_OK or @ref IRR_MEDIA_ERR_ARG.
 */
static int check_geometry(irr_media_kind_t kind, uint32_t size,
                          uint32_t erase_size)
{
    if (!kind_valid(kind) || size == 0u || erase_size == 0u) {
        return IRR_MEDIA_ERR_ARG;
    }
    if (size % erase_size != 0u) {
        return IRR_MEDIA_ERR_ARG;
    }
    return IRR_MEDIA_OK;
}

/** @brief Configure a borrowed callback backend. */
int irr_media_init_backend(irr_media_t *m, irr_media_kind_t kind,
                           const irr_media_ops_t *ops, void *ctx,
                           uint32_t size, uint32_t erase_size)
{
    if (m == NULL || ops == NULL || ctx == NULL || ops->read == NULL ||
        ops->write == NULL || ops->erase == NULL) {
        return IRR_MEDIA_ERR_ARG;
    }
    if (check_geometry(kind, size, erase_size) != IRR_MEDIA_OK) {
        return IRR_MEDIA_ERR_ARG;
    }

    m->kind = kind;
    m->backing = NULL;
    m->size = size;
    m->erase_size = erase_size;
    irr_fault_reset(&m->fault);
    m->ops = ops;
    m->ctx = ctx;
    m->incarnation = 0;
    return IRR_MEDIA_OK;
}

/**
 * @brief Test whether a range spans a configured fault offset.
 * @param fail_off  Fault offset (IRR_FAULT_NONE disables).
 * @param off       Range start.
 * @param len       Range length.
 * @return          true when the range covers the fault.
 */
static bool fault_covers(uint32_t fail_off, uint32_t off, uint32_t len)
{
    return fail_off != IRR_FAULT_NONE && off <= fail_off && fail_off < off + len;
}

/**
 * @brief Validate media state and access bounds.
 * @param m    Media.
 * @param off  Byte offset.
 * @param len  Byte count.
 * @return     @ref IRR_MEDIA_OK or an error.
 */
static int check_bounds(const irr_media_t *m, uint32_t off, uint32_t len)
{
    if (m == NULL || !kind_valid(m->kind) || m->size == 0u || m->erase_size == 0u ||
        (m->ops == NULL && m->backing == NULL) ||
        (m->ops != NULL && (m->ctx == NULL || m->ops->read == NULL ||
                            m->ops->write == NULL || m->ops->erase == NULL))) {
        return IRR_MEDIA_ERR_ARG;
    }
    if (len > m->size || off > m->size - len) {
        return IRR_MEDIA_ERR_BOUNDS;
    }
    return IRR_MEDIA_OK;
}

/**
 * @brief Validate erase/program-unit alignment.
 * @param m    Media.
 * @param off  Byte offset.
 * @param len  Byte count.
 * @return     @ref IRR_MEDIA_OK or @ref IRR_MEDIA_ERR_ALIGN.
 */
static int check_align(const irr_media_t *m, uint32_t off, uint32_t len)
{
    if (off % m->erase_size != 0u || len % m->erase_size != 0u) {
        return IRR_MEDIA_ERR_ALIGN;
    }
    return IRR_MEDIA_OK;
}

/** @brief Read bytes from the media. */
int irr_media_read(irr_media_t *m, uint32_t off, uint8_t *dst, uint32_t len)
{
    if (m == NULL) {
        return IRR_MEDIA_ERR_ARG;
    }
    int r = check_bounds(m, off, len);
    if (r != IRR_MEDIA_OK) {
        return r;
    }
    if (len != 0u && dst == NULL) {
        return IRR_MEDIA_ERR_ARG;
    }
    if (len == 0u) {
        return IRR_MEDIA_OK;
    }
    if (fault_covers(m->fault.fail_read_off, off, len)) {
        m->fault.fail_read_off = IRR_FAULT_NONE;
        m->fault.faults++;
        return IRR_MEDIA_ERR_FAULT;
    }
    if (m->ops != NULL) {
        if (m->ops->read == NULL) {
            return IRR_MEDIA_ERR_ARG;
        }
        return m->ops->read(m->ctx, off, dst, len);
    }
    memcpy(dst, &m->backing[off], len);
    return IRR_MEDIA_OK;
}

/** @brief Write bytes using the media's programming physics. */
int irr_media_write(irr_media_t *m, uint32_t off, const uint8_t *src, uint32_t len)
{
    if (m == NULL) {
        return IRR_MEDIA_ERR_ARG;
    }
    int r = check_bounds(m, off, len);
    if (r != IRR_MEDIA_OK) {
        return r;
    }
    if (len != 0u && src == NULL) {
        return IRR_MEDIA_ERR_ARG;
    }
    if (len == 0u) {
        return IRR_MEDIA_OK;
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

    if (m->ops != NULL) {
        if (m->ops->write == NULL) {
            return IRR_MEDIA_ERR_ARG;
        }
        if (write_len != 0u) {
            r = m->ops->write(m->ctx, off, src, write_len);
            if (r != IRR_MEDIA_OK) {
                return r;
            }
        }
        if (tear) {
            m->fault.tear_write_after = IRR_FAULT_NONE;
            m->fault.faults++;
            return IRR_MEDIA_ERR_FAULT;
        }
        return IRR_MEDIA_OK;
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

/** @brief Erase a media range. */
int irr_media_erase(irr_media_t *m, uint32_t off, uint32_t len)
{
    if (m == NULL) {
        return IRR_MEDIA_ERR_ARG;
    }
    int r = check_bounds(m, off, len);
    if (r != IRR_MEDIA_OK) {
        return r;
    }
    if (len == 0u) {
        return IRR_MEDIA_OK;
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
    if (m->ops != NULL) {
        if (m->ops->erase == NULL) {
            return IRR_MEDIA_ERR_ARG;
        }
        return m->ops->erase(m->ctx, off, len);
    }
    memset(&m->backing[off], 0xFF, len);
    return IRR_MEDIA_OK;
}

/** @brief Flush pending writes, honouring the one-shot sync fault. */
int irr_media_sync(irr_media_t *m)
{
    if (check_bounds(m, 0u, 0u) != IRR_MEDIA_OK) {
        return IRR_MEDIA_ERR_ARG;
    }
    if (m->ops != NULL) {
        if (m->ops->sync == NULL) {
            return IRR_MEDIA_ERR_UNAVAILABLE;
        }
        if (m->fault.fail_sync) {
            m->fault.fail_sync = false;
            m->fault.faults++;
            return IRR_MEDIA_ERR_FAULT;
        }
        return m->ops->sync(m->ctx);
    }
    if (m->fault.fail_sync) {
        m->fault.fail_sync = false;
        m->fault.faults++;
        return IRR_MEDIA_ERR_FAULT;
    }
    return IRR_MEDIA_OK;
}
