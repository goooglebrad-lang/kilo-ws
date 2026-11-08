/**
 * @file persist.c
 * @brief Implementation of the durable device-state snapshot (see persist.h).
 *
 * @req FLS-T-008
 */

#include "shared/data/persist.h"

#include <string.h>

/** @brief Store a little-endian 32-bit value. */
static void put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

/** @brief Load a little-endian 32-bit value. */
static uint32_t get_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

/** @brief Store a little-endian 64-bit value. */
static void put_u64(uint8_t *p, uint64_t v)
{
    put_u32(p, (uint32_t)(v & 0xFFFFFFFFu));
    put_u32(p + 4, (uint32_t)(v >> 32));
}

/** @brief Load a little-endian 64-bit value. */
static uint64_t get_u64(const uint8_t *p)
{
    return (uint64_t)get_u32(p) | ((uint64_t)get_u32(p + 4) << 32);
}

/** @brief Fill a state with safe defaults. */
void irr_persist_state_default(irr_persist_state_t *s)
{
    memset(s, 0, sizeof(*s));
    s->identity_valid = false;
}

/** @brief Pack the state into its fixed blob. */
uint16_t irr_persist_pack(const irr_persist_state_t *s, uint8_t *out,
                          uint16_t out_size)
{
    if (out_size < IRR_PERSIST_BLOB_SIZE) {
        return 0u;
    }

    memset(out, 0, IRR_PERSIST_BLOB_SIZE);
    for (uint16_t i = 0; i < IRR_PERSIST_SERIAL_LEN; i++) {
        out[i] = (uint8_t)s->serial[i];
    }
    put_u32(&out[8], s->calibration_revision);
    put_u64(&out[12], s->water_available_ul);
    uint8_t flags = 0u;
    if (s->water_estimate_valid) {
        flags |= IRR_PERSIST_FLAG_WATER_VALID;
    }
    if (s->time_valid) {
        flags |= IRR_PERSIST_FLAG_TIME_VALID;
    }
    out[20] = flags;
    put_u32(&out[21], s->counters.pump_cycles);
    put_u32(&out[25], s->counters.valve_cycles);
    put_u32(&out[29], (uint32_t)s->counters.pump_runtime_s);
    put_u64(&out[33], s->counters.lifetime_volume_ul);
    return IRR_PERSIST_BLOB_SIZE;
}

/** @brief Unpack and validate a state blob. */
bool irr_persist_unpack(const uint8_t *in, uint16_t in_len, irr_persist_state_t *s)
{
    if (in_len < IRR_PERSIST_BLOB_SIZE) {
        return false;
    }
    for (uint16_t i = 0; i < IRR_PERSIST_SERIAL_LEN; i++) {
        s->serial[i] = (char)in[i];
    }
    s->serial[IRR_PERSIST_SERIAL_LEN - 1u] = '\0';
    s->calibration_revision = get_u32(&in[8]);
    s->water_available_ul = get_u64(&in[12]);
    s->water_estimate_valid = (in[20] & IRR_PERSIST_FLAG_WATER_VALID) != 0u;
    s->time_valid = (in[20] & IRR_PERSIST_FLAG_TIME_VALID) != 0u;
    s->counters.pump_cycles = get_u32(&in[21]);
    s->counters.valve_cycles = get_u32(&in[25]);
    s->counters.pump_runtime_s = (uint64_t)get_u32(&in[29]);
    s->counters.lifetime_volume_ul = get_u64(&in[33]);
    s->identity_valid = true;
    return true;
}

/** @brief Durably save the state through the two-slot store. */
int irr_persist_save(irr_config_store_t *store, const irr_persist_state_t *s)
{
    uint8_t blob[IRR_PERSIST_BLOB_SIZE];
    uint16_t len = irr_persist_pack(s, blob, sizeof(blob));
    if (len == 0u) {
        return -1;
    }
    return irr_config_store_commit(store, IRR_PERSIST_VERSION, blob, len);
}

/** @brief Durably load the state; defaults on media loss. */
int irr_persist_load(irr_config_store_t *store, irr_persist_state_t *s)
{
    irr_persist_state_default(s);
    if (irr_config_store_recover(store) != 0) {
        return -1;
    }
    uint8_t blob[IRR_PERSIST_BLOB_SIZE];
    uint16_t len = 0u;
    uint16_t version = 0u;
    if (irr_config_store_load(store, &version, blob, sizeof(blob), &len) != 0) {
        return -1;
    }
    if (version != IRR_PERSIST_VERSION) {
        return -1;
    }
    return irr_persist_unpack(blob, len, s) ? 0 : -1;
}

/** @brief Target self-check: save then load a snapshot round-trips. */
int irr_persist_selfcheck(void)
{
    static uint8_t backing[2u * IRR_CONFIG_SLOT_SIZE];
    irr_media_t media;
    irr_config_store_t store;

    memset(backing, 0xFF, sizeof(backing));
    irr_media_init(&media, IRR_MEDIA_FRAM, backing, sizeof(backing), 1u);
    irr_config_store_init(&store, &media, 0, IRR_CONFIG_SLOT_SIZE);

    irr_persist_state_t s;
    irr_persist_state_default(&s);
    (void)memcpy(s.serial, "IRR-0001", 8u);
    s.calibration_revision = 7u;
    s.water_available_ul = 42000u;
    s.water_estimate_valid = true;
    s.time_valid = false;
    s.counters.lifetime_volume_ul = 123456u;
    if (irr_persist_save(&store, &s) != 0) {
        return 1;
    }

    irr_persist_state_t out;
    if (irr_persist_load(&store, &out) != 0) {
        return 1;
    }
    if (!out.identity_valid || out.calibration_revision != 7u ||
        out.counters.lifetime_volume_ul != 123456u) {
        return 1;
    }
    return 0;
}
