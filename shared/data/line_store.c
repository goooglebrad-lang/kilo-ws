#include "shared/data/line_store.h"

#include <string.h>

static bool valid(const uint32_t serial[IRR_LINE_STORE_MAX_PCS],
                  const uint8_t mask[IRR_LINE_STORE_MAX_PCS])
{
    for (uint32_t i = 0; i < IRR_LINE_STORE_MAX_PCS; ++i) {
        if ((mask[i] & ~0x0Fu) != 0u || (serial[i] == 0u && mask[i] != 0u)) return false;
        for (uint32_t j = 0; j < i; ++j)
            if (serial[i] != 0u && serial[i] == serial[j]) return false;
    }
    return true;
}

static void encode(uint8_t payload[IRR_LINE_STORE_PAYLOAD_SIZE],
                   const uint32_t serial[IRR_LINE_STORE_MAX_PCS],
                   const uint8_t mask[IRR_LINE_STORE_MAX_PCS])
{
    memset(payload, 0, IRR_LINE_STORE_PAYLOAD_SIZE);
    payload[0] = 2u;
    for (uint32_t i = 0; i < IRR_LINE_STORE_MAX_PCS; ++i) {
        for (uint32_t b = 0; b < 4u; ++b)
            payload[4u + 5u * i + b] = (uint8_t)(serial[i] >> (8u * b));
        payload[8u + 5u * i] = mask[i];
    }
}

static bool decode(const uint8_t *payload, uint8_t len,
                   uint32_t serial[IRR_LINE_STORE_MAX_PCS],
                   uint8_t mask[IRR_LINE_STORE_MAX_PCS])
{
    if (len < 4u || payload[1] != 0u || payload[2] != 0u || payload[3] != 0u) return false;
    if (payload[0] == 1u && len == IRR_LINE_STORE_LEGACY_PAYLOAD_SIZE) {
        for (uint32_t i = 0; i < IRR_LINE_STORE_MAX_PCS; ++i)
            if ((payload[4u + i] & ~0x0Fu) != 0u) return false;
        /* Slot-only evidence is validated, never promoted to serial authority. */
        memset(serial, 0, sizeof(uint32_t) * IRR_LINE_STORE_MAX_PCS);
        memset(mask, 0, IRR_LINE_STORE_MAX_PCS);
        return true;
    }
    if (payload[0] != 2u || len != IRR_LINE_STORE_PAYLOAD_SIZE) return false;
    for (uint32_t i = 0; i < IRR_LINE_STORE_MAX_PCS; ++i) {
        serial[i] = 0u;
        for (uint32_t b = 0; b < 4u; ++b)
            serial[i] |= (uint32_t)payload[4u + 5u * i + b] << (8u * b);
        mask[i] = payload[8u + 5u * i];
    }
    return valid(serial, mask);
}

void irr_line_store_init(irr_line_store_t *store, irr_media_t *media,
                         uint32_t base_off, uint32_t region_size)
{
    if (store == NULL) return;
    memset(store, 0, sizeof(*store));
    store->reconciliation_required = true;
    irr_journal_init(&store->journal, media, base_off, region_size);
}

bool irr_line_store_recover(irr_line_store_t *store)
{
    if (store == NULL) return false;
    store->ready = false;
    store->has_checkpoint = false;
    store->reconciliation_required = true;
    memset(store->mask, 0, sizeof(store->mask));
    memset(store->serial, 0, sizeof(store->serial));
    (void)irr_journal_recover(&store->journal);
    if (!store->journal.ready || store->journal.status != IRR_JOURNAL_OK) return false;
    uint8_t recovered[IRR_LINE_STORE_MAX_PCS] = {0};
    uint32_t serial[IRR_LINE_STORE_MAX_PCS] = {0};
    bool serial_bound = false;
    uint32_t off = 0;
    while (off < store->journal.head) {
        uint8_t frame[IRR_JOURNAL_HEADER_SIZE + IRR_JOURNAL_MAX_PAYLOAD + IRR_JOURNAL_CRC_SIZE];
        uint8_t payload[IRR_JOURNAL_MAX_PAYLOAD], kind, len;
        uint64_t seq;
        uint32_t remain = store->journal.head - off;
        uint32_t want = remain < sizeof(frame) ? remain : (uint32_t)sizeof(frame);
        if (irr_media_read(store->journal.media, store->journal.base_off + off,
                           frame, want) != IRR_MEDIA_OK) return false;
        uint32_t used = irr_journal_decode(frame, want, &seq, &kind, payload, &len);
        if (used == 0u || kind != IRR_JOURNAL_KIND_CHECKPOINT ||
            !decode(payload, len, serial, recovered)) return false;
        if (serial_bound && payload[0] == 1u) return false; /* No schema downgrade. */
        serial_bound = payload[0] == 2u;
        off += used;
    }
    memcpy(store->mask, recovered, sizeof(recovered));
    memcpy(store->serial, serial, sizeof(serial));
    store->has_checkpoint = off != 0u;
    store->reconciliation_required = !serial_bound;
    store->ready = true;
    return true;
}

static bool save(irr_line_store_t *store, const uint32_t serial[IRR_LINE_STORE_MAX_PCS],
                 const uint8_t mask[IRR_LINE_STORE_MAX_PCS])
{
    if (store == NULL) return false;
    if (!store->ready || !store->journal.ready || !valid(serial, mask)) {
        store->ready = false;
        return false;
    }
    uint8_t payload[IRR_LINE_STORE_PAYLOAD_SIZE];
    encode(payload, serial, mask);
    if (irr_journal_append(&store->journal, IRR_JOURNAL_KIND_CHECKPOINT,
                           payload, IRR_LINE_STORE_PAYLOAD_SIZE) == 0u) {
        store->ready = false;
        return false;
    }
    memmove(store->mask, mask, sizeof(store->mask));
    memmove(store->serial, serial, sizeof(store->serial));
    store->has_checkpoint = true;
    store->reconciliation_required = false;
    return true;
}

bool irr_line_store_save(irr_line_store_t *store)
{
    return store != NULL && !store->reconciliation_required && save(store, store->serial, store->mask);
}

bool irr_line_store_reconcile(irr_line_store_t *store,
                              const uint32_t serials[IRR_LINE_STORE_MAX_PCS])
{
    uint8_t mask[IRR_LINE_STORE_MAX_PCS] = {0};
    return serials != NULL && valid(serials, mask) && save(store, serials, mask);
}

static int find(const irr_line_store_t *store, uint32_t serial, uint8_t line)
{
    if (store == NULL || !store->ready || !store->journal.ready || !store->has_checkpoint ||
        store->reconciliation_required || serial == 0u || line >= IRR_LINE_STORE_MAX_LINES)
        return -1;
    for (uint32_t i = 0; i < IRR_LINE_STORE_MAX_PCS; ++i)
        if (store->serial[i] == serial) return (int)i;
    return -1;
}

bool irr_line_store_enabled_serial(const irr_line_store_t *store, uint32_t serial, uint8_t line)
{
    int i = find(store, serial, line);
    return i >= 0 && (store->mask[i] & (uint8_t)(1u << line)) != 0u;
}

bool irr_line_store_disable_serial(irr_line_store_t *store, uint32_t serial, uint8_t line)
{
    int i = find(store, serial, line);
    if (i < 0) return false;
    store->mask[i] &= (uint8_t)~(1u << line);
    return irr_line_store_save(store);
}

bool irr_line_store_enable_serial(irr_line_store_t *store, uint32_t serial, uint8_t line)
{
    int i = find(store, serial, line);
    if (i < 0) return false;
    uint8_t mask[IRR_LINE_STORE_MAX_PCS];
    memcpy(mask, store->mask, sizeof(mask));
    mask[i] |= (uint8_t)(1u << line);
    return save(store, store->serial, mask);
}

bool irr_line_store_enabled(const irr_line_store_t *store, uint32_t pc, uint8_t line)
{
    (void)store; (void)pc; (void)line;
    return false;
}

bool irr_line_store_disable(irr_line_store_t *store, uint32_t pc, uint8_t line)
{
    (void)store; (void)pc; (void)line;
    return false;
}

bool irr_line_store_enable(irr_line_store_t *store, uint32_t pc, uint8_t line)
{
    (void)store; (void)pc; (void)line;
    return false;
}
