#ifndef IRR_SHARED_CONTROL_ZONE_H
#define IRR_SHARED_CONTROL_ZONE_H

/**
 * @file zone.h
 * @brief Zone and scope identity contract (GP-03).
 *
 * @req WC-F-001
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

/** @brief Stable zone ID allocated at commissioning; 0 means "no zone". */
typedef uint64_t irr_zone_id_t;
/** @brief Sentinel zone ID meaning "no zone". */
#define IRR_ZONE_ID_NONE 0ull

/** @brief Hierarchical scope level. */
typedef enum {
    IRR_SCOPE_SYSTEM = 0, /**< Whole system. */
    IRR_SCOPE_PC = 1,     /**< Pressure controller. */
    IRR_SCOPE_LINE = 2,   /**< Distribution line. */
    IRR_SCOPE_ZONE = 3    /**< Individual zone. */
} irr_scope_t;

/** @brief Hydraulic network type. */
typedef enum {
    IRR_NETWORK_NONE = 0,     /**< No network. */
    IRR_NETWORK_PYRAMID = 1,  /**< Pyramid distribution group. */
    IRR_NETWORK_TRUNK = 2     /**< Trunk line through a VC. */
} irr_network_type_t;

/**
 * @brief A zone's commissioned identity.
 *
 * Stable ID, hierarchical scope, and the immutable device/outlet binding.
 * @ref irr_zone_identity_t::physical_outlet is the PC manifold outlet (0..3);
 * it is distinct from any logical destination index.
 */
typedef struct {
    irr_zone_id_t zone_id;      /**< Stable commissioned zone ID. */
    irr_scope_t scope;          /**< Hierarchical scope level. */
    uint32_t pc_serial;         /**< Owning PC serial; 0 = none. */
    uint32_t vc_serial;         /**< Owning VC serial; 0 = VC-less line. */
    uint8_t physical_outlet;    /**< PC outlet 0..3. */
    irr_network_type_t network_type; /**< Hydraulic network type. */
} irr_zone_identity_t;

/** @brief Highest valid physical PC outlet. */
#define IRR_ZONE_PHYSICAL_OUTLET_MAX 3u

/**
 * @brief Test whether an ID is a non-zero commissioned zone ID.
 * @param id  Zone ID.
 * @return    true when valid.
 */
bool irr_zone_id_valid(irr_zone_id_t id);

/**
 * @brief Test whether a scope is a defined, ordered scope level.
 * @param scope  Scope.
 * @return       true when defined.
 */
bool irr_scope_valid(irr_scope_t scope);

/**
 * @brief Test whether a network type is defined.
 * @param type  Network type.
 * @return      true when defined.
 */
bool irr_network_type_valid(irr_network_type_t type);

/**
 * @brief Validate a zone identity.
 *
 * Requires a non-zero ID, defined scope/network, and outlet in range. A
 * ZONE-scoped identity must bind an owning PC serial; a TRUNK-scoped identity
 * must bind a VC serial (a Trunk always flows through a VC).
 *
 * @param z  Zone identity.
 * @return   true when valid.
 */
bool irr_zone_identity_valid(const irr_zone_identity_t *z);

/**
 * @brief Target self-check: exercises the validators so --gc-sections retains them.
 * @return 0 on success, nonzero on failure.
 */
int irr_zone_selfcheck(void);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_CONTROL_ZONE_H */
