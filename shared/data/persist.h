#ifndef IRR_SHARED_DATA_PERSIST_H
#define IRR_SHARED_DATA_PERSIST_H

/**
 * @file persist.h
 * @brief Durable device-state snapshot (S15), shared C11 over config_store.
 *
 * @req FLS-T-008
 *
 * Preserves the serial/calibration identity, the water estimate, the uncertain
 * time flag and the service counters across reboot and media loss. The blob is
 * packed to a fixed 41-byte layout and committed through the two-slot,
 * torn-safe config store. A load that finds no valid slot returns defaults with
 * @c identity_valid false rather than fabricating values (partial history).
 *
 * Packed layout (little-endian):
 * - [0..7] serial (8 bytes, NUL-padded)
 * - [8..11] calibration_revision (u32)
 * - [12..19] water_available_ul (u64)
 * - [20] flags (u8; bit0 = water_estimate_valid, bit1 = time_valid)
 * - [21..24] pump_cycles (u32)
 * - [25..28] valve_cycles (u32)
 * - [29..32] pump_runtime_s (u32)
 * - [33..40] lifetime_volume_ul (u64)
 */

#include <stdbool.h>
#include <stdint.h>

#include "shared/control/maintenance.h"
#include "shared/data/config_store.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Persisted state version. */
#define IRR_PERSIST_VERSION 1u
/** @brief Serial field length in bytes. */
#define IRR_PERSIST_SERIAL_LEN 8u
/** @brief Packed blob size in bytes. */
#define IRR_PERSIST_BLOB_SIZE 41u

/** @brief Flag: water estimate is valid. */
#define IRR_PERSIST_FLAG_WATER_VALID 0x01u
/** @brief Flag: time is valid. */
#define IRR_PERSIST_FLAG_TIME_VALID 0x02u

/** @brief Durable device state. */
typedef struct {
    char serial[IRR_PERSIST_SERIAL_LEN]; /**< Serial, NUL-padded. */
    uint32_t calibration_revision;       /**< Calibration revision. */
    uint64_t water_available_ul;         /**< Estimated available water. */
    bool water_estimate_valid;           /**< Water estimate is usable. */
    bool time_valid;                     /**< Wall-clock was valid. */
    irr_service_counters_t counters;     /**< Service counters. */
    bool identity_valid;                 /**< false when nothing was recovered. */
} irr_persist_state_t;

/**
 * @brief Fill a state with safe defaults.
 * @param s  State.
 */
void irr_persist_state_default(irr_persist_state_t *s);

/**
 * @brief Pack the state into its fixed blob.
 * @param s         State.
 * @param out       Destination buffer.
 * @param out_size  Destination capacity.
 * @return          Blob length.
 */
uint16_t irr_persist_pack(const irr_persist_state_t *s, uint8_t *out,
                          uint16_t out_size);

/**
 * @brief Unpack a state blob.
 * @param in      Blob.
 * @param in_len  Blob length.
 * @param s       Receives the state.
 * @return        false on malformed input.
 */
bool irr_persist_unpack(const uint8_t *in, uint16_t in_len, irr_persist_state_t *s);

/**
 * @brief Durably save the state through the two-slot store.
 * @param store  Backing store.
 * @param s      State.
 * @return       0 on success.
 */
int irr_persist_save(irr_config_store_t *store, const irr_persist_state_t *s);

/**
 * @brief Durably load the state.
 *
 * Returns 0 on success; on media loss returns -1 with a default, unvalidated
 * state (@c identity_valid false).
 *
 * @param store  Backing store.
 * @param s      Receives the state.
 * @return       0 on success.
 */
int irr_persist_load(irr_config_store_t *store, irr_persist_state_t *s);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_DATA_PERSIST_H */
