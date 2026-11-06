#ifndef IRR_SHARED_CONTROL_ZONE_H
#define IRR_SHARED_CONTROL_ZONE_H

/*
 * Zone and scope identity contract (GP-03).
 *
 * A zone is a logical watering target (a Pyramid group, one VC, or a group
 * downstream of a VC), not necessarily one plant or one PC outlet. Zones carry
 * a stable commissioned ID; the physical PC outlet is stored separately from
 * the logical destination so a renumbering or serial replacement never changes
 * a stable identity. Scope identity is hierarchical: system -> PC -> line ->
 * zone/device.
 */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Stable zone ID allocated at commissioning; 0 means "no zone". */
typedef uint64_t irr_zone_id_t;
#define IRR_ZONE_ID_NONE 0ull

typedef enum {
    IRR_SCOPE_SYSTEM = 0,
    IRR_SCOPE_PC = 1,
    IRR_SCOPE_LINE = 2,
    IRR_SCOPE_ZONE = 3
} irr_scope_t;

typedef enum {
    IRR_NETWORK_NONE = 0,
    IRR_NETWORK_PYRAMID = 1,
    IRR_NETWORK_TRUNK = 2
} irr_network_type_t;

/*
 * A zone's commissioned identity: stable ID, hierarchical scope, and the
 * immutable device/outlet binding. `physical_outlet` is the PC manifold outlet
 * (0..3); it is distinct from any logical destination index.
 */
typedef struct {
    irr_zone_id_t zone_id;
    irr_scope_t scope;
    uint32_t pc_serial;         /* owning PC serial; 0 = none */
    uint32_t vc_serial;         /* owning VC serial; 0 = VC-less line */
    uint8_t physical_outlet;    /* PC outlet 0..3 */
    irr_network_type_t network_type;
} irr_zone_identity_t;

#define IRR_ZONE_PHYSICAL_OUTLET_MAX 3u

/* True when the ID is a non-zero commissioned zone ID. */
bool irr_zone_id_valid(irr_zone_id_t id);

/* True when the scope is a defined, ordered scope level. */
bool irr_scope_valid(irr_scope_t scope);

/* True when the network type is a defined value. */
bool irr_network_type_valid(irr_network_type_t type);

/*
 * Validate a zone identity: non-zero ID, defined scope/network, and outlet in
 * range. A ZONE-scoped identity must bind an owning PC serial; a TRUNK-scoped
 * identity must bind a VC serial (a Trunk always flows through a VC).
 */
bool irr_zone_identity_valid(const irr_zone_identity_t *z);

/* Target self-check: exercises the validators so --gc-sections retains them. */
int irr_zone_selfcheck(void);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_CONTROL_ZONE_H */
