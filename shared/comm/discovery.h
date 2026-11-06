#ifndef IRR_SHARED_COMM_DISCOVERY_H
#define IRR_SHARED_COMM_DISCOVERY_H

/*
 * Serial-based discovery and address assignment.
 *
 * Uses a bit-serial trie search (the same scheme as 1-Wire ROM search):
 * at each bit, the master probes for devices that present a 0; when a slot
 * collides, it recurses into the 0-branch then the 1-branch. The result is a
 * unique, deterministic address assignment in traversal order, with duplicate
 * serials and over-capacity reported as bounded faults rather than ambiguous
 * bindings.
 */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define IRR_DISCOVERY_MAX_DEVICES 33u /* 1 PC + 32 VCs (F34) */

typedef enum {
    IRR_DISCOVERY_OK = 0,
    IRR_DISCOVERY_ERR_DUPLICATE = 1,
    IRR_DISCOVERY_ERR_TOO_MANY = 2
} irr_discovery_status_t;

typedef struct {
    uint32_t serial;
    uint8_t addr; /* 1..32 when assigned; 0 when a duplicate */
    bool duplicate;
} irr_discovery_device_t;

typedef struct {
    uint8_t assigned;
    uint8_t duplicate_count;
    irr_discovery_status_t status;
} irr_discovery_result_t;

/* Assign addresses to devices in place (devices[].serial must be set).
 * Returns the outcome; addresses are written into devices[].addr. */
irr_discovery_result_t irr_discovery_assign(irr_discovery_device_t *devices,
                                            uint8_t count);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_DISCOVERY_H */
