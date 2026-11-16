#ifndef IRR_CONTROLLERS_VC_VC_CONTROLLER_H
#define IRR_CONTROLLERS_VC_VC_CONTROLLER_H

/**
 * @file vc_controller.h
 * @brief VC (valve controller) core (S11).
 * @req VC-T-001
 * @req VC-T-002
 * @req VC-T-003
 * @req VC-F-001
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

/**
 * @brief VC valve state-machine states.
 */
typedef enum {
    IRR_VC_STATE_OFF = 0,       /**< boot; valve de-energized */
    IRR_VC_STATE_IDLE = 1,      /**< no lease, valve closed */
    IRR_VC_STATE_OPENING = 2,   /**< energizing, awaiting mechanical open */
    IRR_VC_STATE_OPEN = 3,      /**< valve held open under a live lease */
    IRR_VC_STATE_CLOSING = 4,   /**< de-energizing, awaiting mechanical close */
    IRR_VC_STATE_FAULT = 5      /**< latched fault; requires reset */
} irr_vc_state_t;

/**
 * @brief Addressed command kinds accepted by irr_vc_command().
 */
typedef enum {
    IRR_VC_CMD_OPEN = 0,        /**< open under a lease (arg = lease us) */
    IRR_VC_CMD_CLOSE = 1,       /**< close immediately */
    IRR_VC_CMD_RENEW = 2,       /**< extend the active lease (arg = lease us) */
    IRR_VC_CMD_STOP = 3,        /**< terminal stop; de-energize */
    IRR_VC_CMD_IDENTIFY = 4     /**< bounded LED identification */
} irr_vc_command_kind_t;

/** Identified command acceptance, not physical valve confirmation. */
typedef enum {
    IRR_VC_RESULT_APPLIED = 0,
    IRR_VC_RESULT_DUPLICATE = 1,
    IRR_VC_RESULT_INVALID = 2,
    IRR_VC_RESULT_STALE = 3,
    IRR_VC_RESULT_CONFLICT = 4,
    IRR_VC_RESULT_FAULT = 5
} irr_vc_result_t;

/**
 * @brief Latched fault codes reported by the VC core.
 */
typedef enum {
    IRR_VC_FAULT_NONE = 0,      /**< no fault */
    IRR_VC_FAULT_STUCK = 1,     /**< mechanical mismatch after timeout */
    IRR_VC_FAULT_COIL = 2,      /**< electrical diagnostic failure */
    IRR_VC_FAULT_SENSOR = 3     /**< required sensor missing/invalid */
} irr_vc_fault_t;

/**
 * @brief Commanded LED indication.
 */
typedef enum {
    IRR_VC_LED_OFF = 0,         /**< LED off */
    IRR_VC_LED_ON = 1,          /**< valve open */
    IRR_VC_LED_IDENTIFY = 2,    /**< identification blink */
    IRR_VC_LED_FAULT = 3        /**< fault blink */
} irr_vc_led_t;

/**
 * @brief Static configuration. irr_vc_init applies safe defaults; the owner
 *        may override fields before boot.
 */
typedef struct {
    uint32_t address;              /**< default VC address */
    irr_time_us open_timeout_us;   /**< stuck-open detection window */
    irr_time_us close_timeout_us;  /**< stuck-close detection window */
    irr_time_us identify_window_us;/**< LED identify duration */
} irr_vc_config_t;

/**
 * @brief Sampled inputs. Position feedback is optional (feedback_supported
 *        false on hardware without limit switches); electrical diagnostics are
 *        evidence-carrying booleans, never inferred from the valve position.
 */
typedef struct {
    bool feedback_supported;       /**< limit-switch feedback is available */
    bool open_feedback;            /**< mechanically open */
    bool closed_feedback;          /**< mechanically closed */

    irr_telemetry_t coil_current_ma; /**< coil current */
    bool coil_ok;                  /**< false -> open/short coil */
    irr_telemetry_t supply_mv;     /**< supply voltage */
    bool supply_ok;                /**< supply voltage is in range */

    irr_time_us now_us;            /**< current monotonic time */
} irr_vc_inputs_t;

/**
 * @brief Commanded outputs produced by irr_vc_step().
 */
typedef struct {
    irr_vc_state_t state;          /**< current state */
    bool valve_energized;          /**< commanded output */
    bool valve_open;               /**< commanded position */
    irr_vc_fault_t fault;          /**< current fault */
    bool fault_latched;            /**< fault is latched */
    irr_vc_led_t led;              /**< commanded LED indication */
    uint32_t cycles_this_boot;     /**< completed open/close cycles this boot */
    uint64_t open_us_this_boot;    /**< accumulated energized time this boot */
    bool mechanical_open;          /**< sensed position (feedback) */
    bool mechanical_mismatch;      /**< commanded != sensed */
    bool lease_active;             /**< a live lease is present */
    bool identify_active;          /**< identification window is active */
} irr_vc_outputs_t;

/**
 * @brief Controller context (explicit, no static state).
 */
typedef struct {
    irr_vc_config_t cfg;           /**< applied configuration */

    uint32_t address;              /**< this VC's address */
    uint32_t boot_count;           /**< persisted boot counter */

    irr_vc_state_t state;          /**< current state */
    irr_vc_fault_t fault;          /**< current fault */

    irr_time_us lease_expiry_us;   /**< absolute lease expiry (0 = no lease) */
    uint64_t operation_id;         /**< highest accepted operation this boot */
    uint64_t initial_lease_us;     /**< immutable OPEN intent */
    uint64_t max_total_us;         /**< immutable OPEN intent */
    irr_time_us hard_deadline_us;  /**< immutable local operation deadline */
    uint32_t renewal_seq;          /**< highest accepted renewal sequence */
    uint64_t renewal_lease_us;     /**< intent of the latest renewal */
    irr_time_us transition_started_us; /**< start of the current transition */

    uint32_t cycles_this_boot;     /**< completed cycles this boot */
    uint64_t open_us_this_boot;    /**< commanded energized time, saturates */
    irr_time_us open_started_us;   /**< accounting boundary; never rewound by ticks */

    bool identify_until_us_set;    /**< identification window is armed */
    irr_time_us identify_until_us; /**< absolute identification expiry */
} irr_vc_t;

/**
 * @brief Persistent identity record: [address u32][boot_count u32], committed
 *        through the two-slot config store exactly once per boot (bounded
 *        flash writes).
 */
typedef struct {
    irr_config_store_t store;      /**< two-slot backing store */
    uint32_t address;              /**< persisted address */
    uint32_t boot_count;           /**< persisted boot count */
    bool loaded;                   /**< true when a valid record was loaded */
} irr_vc_identity_t;

/* ------------------------------------------------------------------------- */
/* Controller API                                                             */
/* ------------------------------------------------------------------------- */

/**
 * @brief Fill a config with safe defaults.
 * @param cfg  Configuration to fill.
 */
void irr_vc_config_default(irr_vc_config_t *cfg);

/**
 * @brief Apply the given config (or defaults) and force the safe OFF state.
 * @param vc   Controller context to initialise.
 * @param cfg  Configuration to apply, or NULL for defaults.
 */
void irr_vc_init(irr_vc_t *vc, const irr_vc_config_t *cfg);

/**
 * @brief Boot from the loaded identity.
 *
 * Sets address/boot count, clears per-boot counters and moves OFF -> IDLE with
 * the valve de-energized.
 *
 * @param vc          Controller context.
 * @param address     Boot address.
 * @param boot_count  Persisted boot count.
 */
void irr_vc_boot(irr_vc_t *vc, uint32_t address, uint32_t boot_count);

/**
 * @brief Re-arm from FAULT into IDLE (valve de-energized).
 * @param vc  Controller context.
 * @note Per-boot counters persist across a fault reset.
 */
void irr_vc_reset(irr_vc_t *vc);

/**
 * @brief Deliver an addressed command.
 *
 * @p arg is a lease duration in microseconds for OPEN/RENEW.
 *
 * @param vc      Controller context.
 * @param target  Address the command is directed to.
 * @param cmd     Command kind.
 * @param arg     Command argument (lease duration for OPEN/RENEW).
 * @param now_us  Current monotonic time.
 * @return true when the command was applied; false when ignored (wrong
 *         address, stale/duplicate renewal, terminal fence, or malformed
 *         lease).
 */
bool irr_vc_command(irr_vc_t *vc, uint32_t target, irr_vc_command_kind_t cmd,
                    irr_time_us arg, irr_time_us now_us);

/** Identified wire-safe APIs. IDs increase strictly within a boot session.
 * Reset preserves the terminal fence; reboot/session persistence is external.
 * Relative durations must be positive and fit the signed local clock without
 * overflow. Duplicate OPEN/RENEW never changes a deadline or transition.
 */
irr_vc_result_t irr_vc_open_op(irr_vc_t *vc, uint32_t target,
    uint64_t operation_id, uint64_t lease_us, uint64_t max_total_us,
    irr_time_us now_us);
irr_vc_result_t irr_vc_renew_op(irr_vc_t *vc, uint32_t target,
    uint64_t operation_id, uint32_t renewal_seq, uint64_t lease_us,
    irr_time_us now_us);
irr_vc_result_t irr_vc_close_op(irr_vc_t *vc, uint32_t target,
    uint64_t operation_id, irr_time_us now_us);
/** Enforce expiry before processing any new command or status query. */
void irr_vc_expire(irr_vc_t *vc, irr_time_us now_us);

/**
 * @brief Advance the controller: lease expiry, diagnostics and transitions.
 * @param vc   Controller context.
 * @param in   Sampled inputs for this step.
 * @param out  Commanded outputs for this step.
 */
void irr_vc_step(irr_vc_t *vc, const irr_vc_inputs_t *in, irr_vc_outputs_t *out);

/* ------------------------------------------------------------------------- */
/* Identity persistence                                                       */
/* ------------------------------------------------------------------------- */

/**
 * @brief Pack the identity blob (8 bytes).
 * @param out         Destination buffer of at least 8 bytes.
 * @param address     Address to pack.
 * @param boot_count  Boot count to pack.
 * @return Number of bytes written (8).
 */
uint16_t irr_vc_identity_pack(uint8_t out[8], uint32_t address, uint32_t boot_count);

/**
 * @brief Unpack the identity blob (8 bytes).
 * @param in          Source buffer of at least 8 bytes.
 * @param address     Receives the address (may be NULL).
 * @param boot_count  Receives the boot count (may be NULL).
 * @return true on success.
 */
bool irr_vc_identity_unpack(const uint8_t in[8], uint32_t *address,
                            uint32_t *boot_count);

/**
 * @brief Bind the identity to a two-slot store at the given slot offsets.
 * @param id               Identity record to initialise.
 * @param media            Backing media for the store.
 * @param slot_a_off       Offset of the first slot.
 * @param slot_b_off       Offset of the second slot.
 * @param default_address  Address used when no record loads.
 */
void irr_vc_identity_init(irr_vc_identity_t *id, irr_media_t *media,
                          uint32_t slot_a_off, uint32_t slot_b_off,
                          uint32_t default_address);

/**
 * @brief Load the persisted identity; falls back to default_address and
 *        boot_count 0.
 * @param id  Identity record to load.
 */
void irr_vc_identity_load(irr_vc_identity_t *id);

/**
 * @brief Commit the current identity (one two-slot write).
 * @param id  Identity record to commit.
 * @return 0 on success.
 */
int irr_vc_identity_commit(irr_vc_identity_t *id);

#ifdef __cplusplus
}
#endif

#endif /* IRR_CONTROLLERS_VC_VC_CONTROLLER_H */
