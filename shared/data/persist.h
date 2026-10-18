#ifndef IRR_SHARED_DATA_PERSIST_H
#define IRR_SHARED_DATA_PERSIST_H

/*
 * Durable device-state snapshot (S15), shared C11 over config_store.
 *
 * Preserves the serial/calibration identity, the water estimate, the uncertain
 * time flag and the service counters across reboot and media loss. The blob is
 * packed to a fixed 41-byte layout and committed through the two-slot, torn-safe
 * config store. A load that finds no valid slot returns defaults with
 * identity_valid = false rather than fabricating values (partial history).
 *
 * Packed layout (little-endian):
 *   [0..7]   serial (8 bytes, NUL-padded)
 *   [8..11]  calibration_revision (u32)
 *   [12..19] water_available_ul (u64)
 *   [20]     flags (u8; bit0 = water_estimate_valid, bit1 = time_valid)
 *   [21..24] pump_cycles (u32)
 *   [25..28] valve_cycles (u32)
 *   [29..32] pump_runtime_s (u32)
 *   [33..40] lifetime_volume_ul (u64)
 */

#include <stdbool.h>
#include <stdint.h>

#include "shared/control/maintenance.h"
#include "shared/data/config_store.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IRR_PERSIST_VERSION 1u
#define IRR_PERSIST_SERIAL_LEN 8u
#define IRR_PERSIST_BLOB_SIZE 41u

#define IRR_PERSIST_FLAG_WATER_VALID 0x01u
#define IRR_PERSIST_FLAG_TIME_VALID 0x02u

typedef struct {
    char serial[IRR_PERSIST_SERIAL_LEN];
    uint32_t calibration_revision;
    uint64_t water_available_ul;
    bool water_estimate_valid;
    bool time_valid;
    irr_service_counters_t counters;
    bool identity_valid; /* false when no durable state was recovered */
} irr_persist_state_t;

void irr_persist_state_default(irr_persist_state_t *s);

/* Pack the state into a fixed blob; returns the blob length. */
uint16_t irr_persist_pack(const irr_persist_state_t *s, uint8_t *out,
                          uint16_t out_size);

/* Unpack a blob; returns false on a malformed input. */
bool irr_persist_unpack(const uint8_t *in, uint16_t in_len, irr_persist_state_t *s);

/* Durable save through the two-slot store. Returns 0 on success. */
int irr_persist_save(irr_config_store_t *store, const irr_persist_state_t *s);

/* Durable load. Returns 0 on success; on media loss returns -1 with a default,
 * unvalidated state (identity_valid = false). */
int irr_persist_load(irr_config_store_t *store, irr_persist_state_t *s);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_DATA_PERSIST_H */
