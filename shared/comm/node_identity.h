#ifndef IRR_SHARED_COMM_NODE_IDENTITY_H
#define IRR_SHARED_COMM_NODE_IDENTITY_H

/*
 * Per-node RS-485 identity (serial + role + address) stored in local flash.
 *
 * Every PC/VC boots with a compile-time default identity and then, if a valid
 * record is present at a reserved flash offset, adopts the stored serial and
 * address. A host "builder" writes the record into the device flash image so a
 * fleet can be programmed with unique addresses without recompiling.
 *
 * The record is a fixed 16-byte layout (magic + serial + role + address +
 * reserved + CRC24) placed in a reserved NOR flash region; a blank or corrupt
 * record leaves the caller's compile-time defaults in effect.
 */

#include <stdbool.h>
#include <stdint.h>

#include "shared/data/media.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IRR_NODE_IDENTITY_MAGIC 0x4E444944u /* "NDID" */
#define IRR_NODE_IDENTITY_SIZE 16u
#define IRR_NODE_IDENTITY_REGION_SIZE 64u /* reserved flash region */

typedef struct {
    uint32_t magic;
    uint32_t serial;
    uint8_t role;   /* irr_dev_role_t (VC=0, PC=1) */
    uint8_t address;
    uint8_t reserved[2];
    uint32_t crc;   /* CRC24 over the preceding 12 bytes */
} irr_node_identity_t;

/* Fill a record with the magic + fields + integrity CRC. */
void irr_node_identity_make(irr_node_identity_t *out, uint32_t serial,
                            uint8_t role, uint8_t address);

/* Validate magic + CRC without touching media. */
bool irr_node_identity_valid(const irr_node_identity_t *in);

/* Read a record from flash at `offset`. Returns true when valid. */
bool irr_node_identity_load(const irr_media_t *media, uint32_t offset,
                            irr_node_identity_t *out);

/* Write a record to flash at `offset` (erase + program for NOR). Returns true
 * on success. */
bool irr_node_identity_store(irr_media_t *media, uint32_t offset,
                             const irr_node_identity_t *in);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_NODE_IDENTITY_H */
