#ifndef IRR_SHARED_COMM_NODE_IDENTITY_H
#define IRR_SHARED_COMM_NODE_IDENTITY_H

/**
 * @file node_identity.h
 * @brief Per-node RS-485 identity (serial + role + address) stored in local
 *        flash.
 *
 * @req COM-T-010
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

/** @brief Identity record magic ("NDID"). */
#define IRR_NODE_IDENTITY_MAGIC 0x4E444944u
/** @brief Encoded record size in bytes. */
#define IRR_NODE_IDENTITY_SIZE 16u
/** @brief Reserved flash region size in bytes. */
#define IRR_NODE_IDENTITY_REGION_SIZE 64u

/** @brief Stored per-node identity record. */
typedef struct {
    uint32_t magic;     /**< Identity magic. */
    uint32_t serial;    /**< Device serial. */
    uint8_t role;       /**< irr_dev_role_t (VC=0, PC=1). */
    uint8_t address;    /**< RS-485 address. */
    uint8_t reserved[2];/**< Padding. */
    uint32_t crc;       /**< CRC-24 over the preceding 12 bytes. */
} irr_node_identity_t;

/**
 * @brief Fill a record with the magic, fields and integrity CRC.
 * @param out      Record to fill.
 * @param serial   Device serial.
 * @param role     Device role.
 * @param address  RS-485 address.
 */
void irr_node_identity_make(irr_node_identity_t *out, uint32_t serial,
                            uint8_t role, uint8_t address);

/**
 * @brief Validate magic, CRC, role (VC=0/PC=1) and address (1..254).
 * @param in  Record.
 * @return    true when intact and semantically valid; callers check expected role.
 */
bool irr_node_identity_valid(const irr_node_identity_t *in);

/**
 * @brief Read and validate a record from flash.
 * @param media   Backing media.
 * @param offset  Record offset.
 * @param out     Receives the record.
 * @return        true when a valid record was read.
 */
bool irr_node_identity_load(const irr_media_t *media, uint32_t offset,
                             irr_node_identity_t *out);

/** Load only the role commissioned for this firmware; CRC alone cannot qualify
 * a PC identity for a VC (or vice versa). No stored/wire layout changes. */
static inline bool irr_node_identity_load_role(const irr_media_t *media,
    uint32_t offset, uint8_t role, irr_node_identity_t *out)
{
    return irr_node_identity_load(media, offset, out) && out->role == role;
}

/**
 * @brief Validate then write a record to flash (erase + program for NOR).
 * @param media   Backing media.
 * @param offset  Record offset.
 * @param in      Record to write.
 * @return        true on success.
 */
bool irr_node_identity_store(irr_media_t *media, uint32_t offset,
                             const irr_node_identity_t *in);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_NODE_IDENTITY_H */
