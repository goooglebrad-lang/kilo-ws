#ifndef IRR_SHARED_CONTROL_STANDALONE_H
#define IRR_SHARED_CONTROL_STANDALONE_H

/**
 * @file standalone.h
 * @brief Standalone PC program and AUTO/SLAVE handover (S13), shared C11.
 *
 * @req PC-F-002
 *
 * A PC-only program is loaded and read back before it can be enabled; enabling
 * standalone authority is always explicit, so disconnecting the WC alone never
 * enables AUTO. Ownership changes (AUTO/SLAVE/TEST) require the delivery to be
 * stopped first.
 */

#include <stdbool.h>
#include <stdint.h>

#include "shared/control/scheduler.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Maximum entries in a standalone program. */
#define IRR_STANDALONE_MAX_PROGRAMS 4

/** @brief Delivery-authority mode. */
typedef enum {
    IRR_MODE_SLAVE = 0, /**< WC-managed. */
    IRR_MODE_AUTO = 1,  /**< Standalone program authority. */
    IRR_MODE_TEST = 2   /**< Maintenance test. */
} irr_mode_t;

/** @brief One standalone program entry. */
typedef struct {
    irr_recurrence_t schedule; /**< Recurrence schedule. */
    uint64_t dose_ul;          /**< Dose volume in microlitres. */
} irr_standalone_entry_t;

/** @brief A standalone PC program. */
typedef struct {
    uint8_t count; /**< 0..IRR_STANDALONE_MAX_PROGRAMS. */
    irr_standalone_entry_t entry[IRR_STANDALONE_MAX_PROGRAMS]; /**< Entries. */
    bool valid;    /**< Loaded and read-back verified. */
    bool enabled;  /**< Explicit standalone authority granted. */
} irr_standalone_program_t;

/** @brief Standalone mode, program and delivery ownership state. */
typedef struct {
    irr_mode_t mode;                  /**< Current mode. */
    irr_standalone_program_t program; /**< Loaded program. */
    bool delivery_active;             /**< A delivery is active. */
} irr_standalone_t;

/**
 * @brief Initialise standalone state (SLAVE, no program).
 * @param s  Standalone state.
 */
void irr_standalone_init(irr_standalone_t *s);

/**
 * @brief Load a program.
 *
 * The program is only valid after read-back verification.
 *
 * @param s  Standalone state.
 * @param p  Program to load.
 * @return   true when the program was accepted for verification.
 */
bool irr_standalone_load(irr_standalone_t *s, const irr_standalone_program_t *p);

/**
 * @brief Verify the loaded program matches (read-back).
 *
 * Marks the program valid on match.
 *
 * @param s  Standalone state.
 * @param p  Program to compare against the loaded copy.
 * @return   true on match.
 */
bool irr_standalone_readback(irr_standalone_t *s,
                             const irr_standalone_program_t *p);

/**
 * @brief Explicitly enable standalone authority.
 *
 * A WC disconnect never enables standalone authority.
 *
 * @param s  Standalone state.
 * @return   true when the program was valid and authority was enabled.
 */
bool irr_standalone_enable(irr_standalone_t *s);

/**
 * @brief Explicitly disable standalone authority.
 * @param s  Standalone state.
 */
void irr_standalone_disable(irr_standalone_t *s);

/**
 * @brief Change mode.
 *
 * Rejected while a delivery is active (stop before ownership change, SC56).
 *
 * @param s     Standalone state.
 * @param mode  Requested mode.
 * @return      true when the mode was changed.
 */
bool irr_standalone_set_mode(irr_standalone_t *s, irr_mode_t mode);

/**
 * @brief Mark a delivery as started (fences ownership changes).
 * @param s  Standalone state.
 */
void irr_standalone_delivery_started(irr_standalone_t *s);

/**
 * @brief Mark a delivery as stopped.
 * @param s  Standalone state.
 */
void irr_standalone_delivery_stopped(irr_standalone_t *s);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_CONTROL_STANDALONE_H */
