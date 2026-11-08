#ifndef IRR_SHARED_COMM_DISCOVERY_H
#define IRR_SHARED_COMM_DISCOVERY_H

/**
 * @file discovery.h
 * @brief Serial-based discovery and address assignment.
 *
 * @req COM-T-001
 * @req COM-T-002
 * @req COM-T-007
 *
 * Uses a bit-serial trie search (the same scheme as 1-Wire ROM search): at each
 * bit, the master probes for devices that present a 0; when a slot collides, it
 * recurses into the 0-branch then the 1-branch. The result is a unique,
 * deterministic address assignment in traversal order, with duplicate serials
 * and over-capacity reported as bounded faults rather than ambiguous bindings.
 */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Maximum discoverable devices: 1 PC + 32 VCs (F34). */
#define IRR_DISCOVERY_MAX_DEVICES 33u

/** @brief Discovery outcome codes. */
typedef enum {
    IRR_DISCOVERY_OK = 0,          /**< Every device was assigned uniquely. */
    IRR_DISCOVERY_ERR_DUPLICATE = 1, /**< Duplicate serials were detected. */
    IRR_DISCOVERY_ERR_TOO_MANY = 2   /**< More devices than capacity. */
} irr_discovery_status_t;

/** @brief One discovered device. */
typedef struct {
    uint32_t serial;  /**< Device serial presented during discovery. */
    uint8_t addr;     /**< Assigned address 1..32; 0 for a duplicate. */
    bool duplicate;   /**< Serial collided with an earlier device. */
} irr_discovery_device_t;

/** @brief Summary of an address-assignment pass. */
typedef struct {
    uint8_t assigned;        /**< Number of addresses assigned. */
    uint8_t duplicate_count; /**< Number of duplicate devices. */
    irr_discovery_status_t status; /**< Overall outcome. */
} irr_discovery_result_t;

/**
 * @brief Assign addresses to devices in place.
 *
 * @p devices[].serial must be set by the caller; assigned addresses are
 * written into @p devices[].addr.
 *
 * @param devices  Device array.
 * @param count    Number of devices.
 * @return         Outcome summary.
 */
irr_discovery_result_t irr_discovery_assign(irr_discovery_device_t *devices,
                                            uint8_t count);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_DISCOVERY_H */
