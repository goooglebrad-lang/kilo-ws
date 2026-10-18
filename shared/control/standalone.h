#ifndef IRR_SHARED_CONTROL_STANDALONE_H
#define IRR_SHARED_CONTROL_STANDALONE_H

/*
 * Standalone PC program and AUTO/SLAVE handover (S13), shared C11.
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

#define IRR_STANDALONE_MAX_PROGRAMS 4

typedef enum {
    IRR_MODE_SLAVE = 0, /* WC-managed */
    IRR_MODE_AUTO = 1,  /* standalone program authority */
    IRR_MODE_TEST = 2   /* maintenance test */
} irr_mode_t;

typedef struct {
    irr_recurrence_t schedule;
    uint64_t dose_ul;
} irr_standalone_entry_t;

typedef struct {
    uint8_t count; /* 0..IRR_STANDALONE_MAX_PROGRAMS */
    irr_standalone_entry_t entry[IRR_STANDALONE_MAX_PROGRAMS];
    bool valid;    /* loaded + read back verified */
    bool enabled;  /* explicit standalone authority */
} irr_standalone_program_t;

typedef struct {
    irr_mode_t mode;
    irr_standalone_program_t program;
    bool delivery_active;
} irr_standalone_t;

void irr_standalone_init(irr_standalone_t *s);

/* Load a program; it is only valid after read-back verification. */
bool irr_standalone_load(irr_standalone_t *s, const irr_standalone_program_t *p);

/* Verify the loaded program matches (read-back). Marks the program valid on
 * match. Returns true on match. */
bool irr_standalone_readback(irr_standalone_t *s,
                             const irr_standalone_program_t *p);

/* Explicitly enable/disable standalone authority. Disconnect never enables. */
bool irr_standalone_enable(irr_standalone_t *s);
void irr_standalone_disable(irr_standalone_t *s);

/* Change mode. Rejected while a delivery is active (stop before ownership
 * change, SC56). */
bool irr_standalone_set_mode(irr_standalone_t *s, irr_mode_t mode);

/* Mark delivery started/stopped (used to fence ownership changes). */
void irr_standalone_delivery_started(irr_standalone_t *s);
void irr_standalone_delivery_stopped(irr_standalone_t *s);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_CONTROL_STANDALONE_H */
