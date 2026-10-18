#ifndef IRR_CONTROLLERS_VC_VC_CONTROLLER_H
#define IRR_CONTROLLERS_VC_VC_CONTROLLER_H

/*
 * VC (valve controller) core (S11).
 *
 * The VC is C11 application logic with an explicit context (irr_vc_t): no heap,
 * no C++ runtime. It owns exactly one valve, answers only its own address, and
 * de-energizes the valve on reset and at lease expiry. Position feedback and
 * electrical diagnostics are optional and quality-carrying; an unsupported
 * check is reported explicitly rather than fabricated as PASS.
 *
 * Safety invariants:
 *  - The valve is OFF at boot and at lease expiry; a stale or duplicate renewal
 *    cannot reactivate it (a fresh OPEN with a valid lease is required).
 *  - Only an addressed command for this VC changes its valve.
 *  - The commanded valve position is reported separately from the sensed
 *    (mechanical) position; a persistent mismatch is a fault, not a PASS.
 *  - Identity/counter persistence is bounded: one two-slot commit per boot.
 */

#include <stdbool.h>
#include <stdint.h>

#include "shared/control/quality.h"
#include "shared/control/time.h"
#include "shared/data/config_store.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------------- */
/* Types                                                                      */
/* ------------------------------------------------------------------------- */

typedef enum {
    IRR_VC_STATE_OFF = 0,       /* boot; valve de-energized */
    IRR_VC_STATE_IDLE = 1,      /* no lease, valve closed */
    IRR_VC_STATE_OPENING = 2,   /* energizing, awaiting mechanical open */
    IRR_VC_STATE_OPEN = 3,      /* valve held open under a live lease */
    IRR_VC_STATE_CLOSING = 4,   /* de-energizing, awaiting mechanical close */
    IRR_VC_STATE_FAULT = 5      /* latched fault; requires reset */
} irr_vc_state_t;

typedef enum {
    IRR_VC_CMD_OPEN = 0,        /* open under a lease (arg = lease us) */
    IRR_VC_CMD_CLOSE = 1,       /* close immediately */
    IRR_VC_CMD_RENEW = 2,       /* extend the active lease (arg = lease us) */
    IRR_VC_CMD_STOP = 3,        /* terminal stop; de-energize */
    IRR_VC_CMD_IDENTIFY = 4     /* bounded LED identification */
} irr_vc_command_kind_t;

typedef enum {
    IRR_VC_FAULT_NONE = 0,
    IRR_VC_FAULT_STUCK = 1,     /* mechanical mismatch after timeout */
    IRR_VC_FAULT_COIL = 2,      /* electrical diagnostic failure */
    IRR_VC_FAULT_SENSOR = 3     /* required sensor missing/invalid */
} irr_vc_fault_t;

typedef enum {
    IRR_VC_LED_OFF = 0,
    IRR_VC_LED_ON = 1,          /* valve open */
    IRR_VC_LED_IDENTIFY = 2,    /* identification blink */
    IRR_VC_LED_FAULT = 3        /* fault blink */
} irr_vc_led_t;

/* Static configuration. irr_vc_init applies safe defaults; the owner may
 * override fields before boot. */
typedef struct {
    uint32_t address;              /* default VC address */
    irr_time_us open_timeout_us;   /* stuck-open detection window */
    irr_time_us close_timeout_us;  /* stuck-close detection window */
    irr_time_us identify_window_us;/* LED identify duration */
} irr_vc_config_t;

/* Sampled inputs. Position feedback is optional (feedback_supported false on
 * hardware without limit switches); electrical diagnostics are evidence-carrying
 * booleans, never inferred from the valve position. */
typedef struct {
    bool feedback_supported;
    bool open_feedback;            /* mechanically open */
    bool closed_feedback;          /* mechanically closed */

    irr_telemetry_t coil_current_ma;
    bool coil_ok;                  /* false -> open/short coil */
    irr_telemetry_t supply_mv;
    bool supply_ok;

    irr_time_us now_us;
} irr_vc_inputs_t;

/* Commanded outputs. */
typedef struct {
    irr_vc_state_t state;
    bool valve_energized;          /* commanded output */
    bool valve_open;               /* commanded position */
    irr_vc_fault_t fault;
    bool fault_latched;
    irr_vc_led_t led;
    uint32_t cycles_this_boot;     /* completed open/close cycles this boot */
    uint64_t open_us_this_boot;    /* accumulated energized time this boot */
    bool mechanical_open;          /* sensed position (feedback) */
    bool mechanical_mismatch;      /* commanded != sensed */
    bool lease_active;
    bool identify_active;
} irr_vc_outputs_t;

/* Controller context (explicit, no static state). */
typedef struct {
    irr_vc_config_t cfg;

    uint32_t address;
    uint32_t boot_count;

    irr_vc_state_t state;
    irr_vc_fault_t fault;

    irr_time_us lease_expiry_us;
    irr_time_us transition_started_us;

    uint32_t cycles_this_boot;
    uint64_t open_us_this_boot;
    irr_time_us open_started_us;

    bool identify_until_us_set;
    irr_time_us identify_until_us;
} irr_vc_t;

/* Persistent identity record: [address u32][boot_count u32], committed through
 * the two-slot config store exactly once per boot (bounded flash writes). */
typedef struct {
    irr_config_store_t store;
    uint32_t address;
    uint32_t boot_count;
    bool loaded;
} irr_vc_identity_t;

/* ------------------------------------------------------------------------- */
/* Controller API                                                             */
/* ------------------------------------------------------------------------- */

void irr_vc_config_default(irr_vc_config_t *cfg);

/* Apply the given config (or defaults) and force the safe OFF state. */
void irr_vc_init(irr_vc_t *vc, const irr_vc_config_t *cfg);

/* Boot from the loaded identity: set address/boot count, clear per-boot
 * counters and move OFF -> IDLE with the valve de-energized. */
void irr_vc_boot(irr_vc_t *vc, uint32_t address, uint32_t boot_count);

/* Re-arm from FAULT into IDLE (valve de-energized). Per-boot counters persist. */
void irr_vc_reset(irr_vc_t *vc);

/*
 * Deliver an addressed command. Returns false when ignored (wrong address,
 * stale/duplicate renewal, terminal fence, or malformed lease). arg is a lease
 * duration in microseconds for OPEN/RENEW.
 */
bool irr_vc_command(irr_vc_t *vc, uint32_t target, irr_vc_command_kind_t cmd,
                    irr_time_us arg, irr_time_us now_us);

/* Advance the controller: evaluate lease expiry, diagnostics and transitions. */
void irr_vc_step(irr_vc_t *vc, const irr_vc_inputs_t *in, irr_vc_outputs_t *out);

/* ------------------------------------------------------------------------- */
/* Identity persistence                                                       */
/* ------------------------------------------------------------------------- */

/* Pack/unpack the identity blob (8 bytes). */
uint16_t irr_vc_identity_pack(uint8_t out[8], uint32_t address, uint32_t boot_count);
bool irr_vc_identity_unpack(const uint8_t in[8], uint32_t *address,
                            uint32_t *boot_count);

/* Bind the identity to a two-slot store at the given slot offsets. */
void irr_vc_identity_init(irr_vc_identity_t *id, irr_media_t *media,
                          uint32_t slot_a_off, uint32_t slot_b_off,
                          uint32_t default_address);

/* Load the persisted identity; falls back to default_address/boot_count 0. */
void irr_vc_identity_load(irr_vc_identity_t *id);

/* Commit the current identity (one two-slot write). Returns 0 on success. */
int irr_vc_identity_commit(irr_vc_identity_t *id);

#ifdef __cplusplus
}
#endif

#endif /* IRR_CONTROLLERS_VC_VC_CONTROLLER_H */
