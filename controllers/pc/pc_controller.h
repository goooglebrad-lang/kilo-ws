#ifndef IRR_CONTROLLERS_PC_PC_CONTROLLER_H
#define IRR_CONTROLLERS_PC_PC_CONTROLLER_H

/**
 * @file pc_controller.h
 * @brief PC (pump controller) local actuator and safety core (S10).
 * @req PC-T-004
 * @req PC-T-005
 * @req PC-T-006
 *
 * The PC is C11 application logic with an explicit context (irr_pc_t): no heap,
 * no static mutable state, no C++ runtime. It owns the pump/valve outputs, the
 * hydraulic protection loops and the dose metering; the WC coordinator (S12)
 * and the standalone scheduler (S13) issue orders and renew permits through the
 * same narrow API.
 *
 * Safety invariants:
 *  - A reset/expiry/pressure/time/volume fault always leaves every output off.
 *  - A terminal STOP (or any latched fault) fences the operation: a stale
 *    START/RENEW cannot reactivate it. irr_pc_reset() only re-arms a state that
 *    carries no active delivery, physical hazard lockout or unverified stop;
 *    it never manufactures evidence that a hazard or flow has cleared.
 *  - A stop is verified only from valid flow telemetry showing no flow.
 *  - The reserve pump is tried at most once, and only on a *verified* pump
 *    failure (never on a low-flow/pressure symptom, which is hydraulic).
 *  - The lifetime meter is cumulative and never reset; dose metering resumes a
 *    partial dose across a pump change without double-counting.
 */

#include <stdbool.h>
#include <stdint.h>

#include "shared/control/operation.h"
#include "shared/control/quality.h"
#include "shared/control/time.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------------- */
/* Types                                                                      */
/* ------------------------------------------------------------------------- */

/**
 * @brief PC dose state-machine states.
 */
typedef enum {
    IRR_PC_STATE_OFF = 0,       /**< power-up; all outputs de-energized */
    IRR_PC_STATE_IDLE = 1,      /**< ready, no active order */
    IRR_PC_STATE_PRIMING = 2,   /**< pump on, ramp/startup envelope */
    IRR_PC_STATE_DELIVERING = 3,/**< valve open, metering pulses */
    IRR_PC_STATE_COASTING = 4,  /**< pump off, counting coast pulses */
    IRR_PC_STATE_STOPPED = 5,   /**< terminal stop; reset only when verified */
    IRR_PC_STATE_FAULT = 6      /**< latched fault; safe reset/boot only */
} irr_pc_state_t;

/** @brief Number of manifold outlets (0..3). */
#define IRR_PC_VALVE_COUNT 4u
/** @brief Highest valid manifold outlet index. */
#define IRR_PC_VALVE_INDEX_MAX (IRR_PC_VALVE_COUNT - 1u)

/**
 * @brief Pump selection for the commanded output.
 */
typedef enum {
    IRR_PC_PUMP_MAIN = 0,       /**< main pump selected */
    IRR_PC_PUMP_RESERVE = 1,    /**< reserve pump selected */
    IRR_PC_PUMP_NONE = 2        /**< no pump selected */
} irr_pc_pump_sel_t;

/**
 * @brief Latched fault codes reported by the PC core.
 */
typedef enum {
    IRR_PC_FAULT_NONE = 0,                  /**< no fault */
    IRR_PC_FAULT_WET = 1,                   /**< enclosure wet (latched) */
    IRR_PC_FAULT_PRESSURE = 2,              /**< pressure disagreement */
    IRR_PC_FAULT_BLOCKAGE = 3,              /**< outlet blockage */
    IRR_PC_FAULT_EMPTY_TANK = 4,            /**< tank below low threshold */
    IRR_PC_FAULT_LEAK = 5,                  /**< hydraulic leak / sustained flow */
    IRR_PC_FAULT_STUCK_OPEN = 6,            /**< valve/VC open with unintended flow */
    IRR_PC_FAULT_STUCK_CLOSED = 7,          /**< valve open but no flow */
    IRR_PC_FAULT_SENSOR = 8,                /**< required sensor invalid */
    IRR_PC_FAULT_PUMP = 9,                  /**< main+reserve exhausted */
    IRR_PC_FAULT_ISOLATION = 10             /**< isolation unavailable (standalone) */
} irr_pc_fault_t;

/**
 * @brief Delivery order: target volume on one outlet, with an absolute
 *        completion deadline and a lease/permit that must be renewed to stay
 *        live.
 */
typedef struct {
    uint32_t valve_index;     /**< 0..3 outlet */
    uint64_t volume_ul;       /**< target dose, 1..UINT64_MAX-1 microlitres */
    irr_time_us deadline;     /**< absolute time to complete delivery */
    irr_time_us permit_expiry;/**< absolute time the permit lapses */
} irr_pc_order_t;

/**
 * @brief Static configuration. irr_pc_init applies safe defaults; fields can
 *        then be overridden by the owner before the first order.
 */
typedef struct {
    uint32_t ul_per_pulse;              /**< microlitres credited per flow pulse */
    uint64_t pressure_full_scale_pa;    /**< pressure sensor full scale (Pa) */
    uint32_t pressure_disagreement_permille; /**< trip, permille of full scale */
    uint64_t max_pressure_pa;           /**< blockage trip (Pa) */
    uint32_t tank_low_permille;         /**< empty-tank threshold (permille) */
    irr_time_us prime_us;               /**< startup envelope */
    irr_time_us coast_us;               /**< stop coast envelope */
    uint32_t dose_guard_min_pulses;     /**< min resolvable dose (SC71) */
} irr_pc_config_t;

/**
 * @brief Sampled inputs. Every quantity is telemetry (value+scale+quality+time);
 *        pump failure and valve/VC feedback are verified discrete signals,
 *        never inferred from a flow symptom.
 */
typedef struct {
    irr_telemetry_t pressure_in_pa;     /**< pump outlet pressure */
    irr_telemetry_t pressure_out_pa;    /**< downstream (post-valve) pressure */
    irr_telemetry_t flow_lps;           /**< flow rate, L/s */
    irr_telemetry_t tank_level;         /**< tank level, permille */
    irr_telemetry_t main_pump_current_ma;    /**< main pump current */
    irr_telemetry_t reserve_pump_current_ma; /**< reserve pump current */

    bool main_pump_failed;              /**< verified failure signal */
    bool reserve_pump_failed;           /**< verified failure signal */
    bool reserve_pump_installed;        /**< reserve pump is fitted */

    bool valve_open_feedback;           /**< sensed valve position */
    bool vc_open;                       /**< downstream VC sensed open */

    bool enclosure_wet;                 /**< enclosure wet evidence */

    uint64_t flow_pulses;               /**< cumulative pulse count (monotonic) */
    bool flow_sensor_ok;                /**< flow sensor healthy */

    bool isolation_available;           /**< can verify upstream isolation */
    bool isolation_verified;            /**< isolation confirmed closed */

    bool standalone_mode;               /**< running without a coordinator */

    irr_time_us now_us;                 /**< current monotonic time */
} irr_pc_inputs_t;

/**
 * @brief Commanded outputs produced by irr_pc_step().
 */
typedef struct {
    bool pump_on;                       /**< pump commanded on */
    irr_pc_pump_sel_t pump_sel;         /**< selected pump */
    bool valve_open;                    /**< valve commanded open */
    uint8_t valve_index;                /**< active order's outlet (0..3) */
    irr_pc_state_t state;               /**< current state */
    irr_pc_fault_t fault;               /**< current fault */
    bool fault_latched;                 /**< fault is latched */
    bool terminal_stopped;              /**< terminal STOP reached */
    uint64_t lifetime_pulses;           /**< cumulative, never reset */
    uint64_t dose_pulses;               /**< this order */
    uint64_t lifetime_ul;               /**< cumulative, microlitres */
    uint64_t dose_ul;                   /**< this order, microlitres */
    bool dose_complete;                 /**< target reached and stop verified */
    bool stop_verified;                 /**< valid telemetry proved no flow */
    bool resource_locked;               /**< LOCKED_OUT: sustained post-stop flow */
    bool needs_manual_intervention;     /**< SC72: standalone isolation lockout */
} irr_pc_outputs_t;

/* ------------------------------------------------------------------------- */
/* Controller context                                                          */
/* ------------------------------------------------------------------------- */

/**
 * @brief PC controller context (explicit, no static mutable state).
 */
typedef struct {
    irr_pc_config_t cfg;                /**< applied configuration */

    irr_pc_state_t state;               /**< current state */
    irr_pc_fault_t fault;               /**< current fault */

    irr_pc_pump_sel_t pump_sel;         /**< selected pump */
    bool reserve_tried;                 /**< reserve attempted at most once */

    bool order_active;                  /**< an order is active */
    irr_pc_order_t order;               /**< active order */
    irr_time_us start_received_us;      /**< immutable admission receipt time */
    irr_time_us initial_permit_expiry;  /**< original START intent, before renewal */
    irr_time_us last_renewal_duration_us; /**< exact duration for renewal replay */
    irr_operation_id_t active_operation_id; /**< active order's ID (NONE = legacy) */
    irr_operation_id_t last_operation_id;   /**< admission/cancellation high-water mark
                                             * (RAM only; survives reset, not boot) */
    uint32_t last_renewal_seq;              /**< latest accepted renewal sequence */
    bool renewal_seq_seen;                  /**< false until the first renewal */

    uint64_t lifetime_pulses;           /**< cumulative pulse meter */
    bool lifetime_pulses_overflow;      /**< sticky loss of pulse-meter precision */
    uint64_t dose_pulses_at_start;      /**< lifetime pulse at order start */
    uint64_t flow_pulses_prev;          /**< previous sample for delta */
    uint64_t dose_pulses_latched;       /**< metered dose preserved at terminal (F11) */
    bool dose_latched;                  /**< true when a completed dose is latched */

    irr_time_us prime_started_us;       /**< pump-on instant */
    irr_time_us coast_started_us;       /**< pump-off instant */

    irr_validity_t flow_validity;       /**< qualification of the flow meter */
    bool stop_verified;                 /**< stop proven by valid no-flow telemetry */
    bool resource_locked;               /**< sustained post-stop flow lockout */
    bool dose_complete;                 /**< target dose reached */
    bool needs_manual_intervention;     /**< standalone isolation lockout */
    bool hazard_latched;                /**< WET/STUCK_OPEN/LEAK/ISOLATION evidence
                                         * is sticky; reset cannot clear it */
} irr_pc_t;

/* ------------------------------------------------------------------------- */
/* API                                                                         */
/* ------------------------------------------------------------------------- */

/**
 * @brief Fill a config with safe defaults.
 * @param cfg  Configuration to fill.
 */
void irr_pc_config_default(irr_pc_config_t *cfg);

/**
 * @brief Apply the given config (or defaults when cfg is NULL) and force the
 *        safe OFF state.
 * @param pc   Controller context to initialise.
 * @param cfg  Configuration to apply, or NULL for defaults.
 */
void irr_pc_init(irr_pc_t *pc, const irr_pc_config_t *cfg);

/**
 * @brief Re-arm from a safe terminal state into IDLE.
 *
 * Returns false without touching any state when the reset would erase safety
 * evidence:
 *  - an order is still active (PRIMING/DELIVERING/COASTING or order_active),
 *  - a leak resource lockout or isolation manual-intervention lockout is set,
 *  - a FAULT is a WET, STUCK_OPEN, leak or isolation hazard, or
 *  - the terminal stop was not verified from valid no-flow telemetry.
 *
 * On success it clears the latched fault and terminal flags, but preserves the
 * lifetime meter, the operation-ID admission high-water mark, and the most
 * recent latched dose/validity until the next START. A local re-arm is not a
 * reboot; the high-water mark is volatile and is cleared only by
 * irr_pc_init() (boot).
 *
 * @param pc      Controller context.
 * @param now_us  Current monotonic time.
 * @return true when the reset succeeded; false when it was refused.
 */
bool irr_pc_reset(irr_pc_t *pc, irr_time_us now_us);

/**
 * @brief Accept a delivery order on the legacy (no operation ID) path.
 *
 * Returns false (rejected) when the order is infeasible (below resolution or
 * beyond the time budget), when a terminal operation is fenced, or when a
 * permit is not present. Legacy path: no operation identity. It works only
 * before any identified ID is admitted in the current power session;
 * afterwards ID 0 is fenced like any other non-increasing ID and it can never
 * re-arm a terminal STOP.
 *
 * @param pc      Controller context.
 * @param order   Requested delivery order.
 * @param now_us  Current monotonic time.
 * @return true when the order was accepted; false when rejected.
 */
bool irr_pc_start(irr_pc_t *pc, const irr_pc_order_t *order, irr_time_us now_us);

/**
 * @brief Fenced START (F02/F28) carrying the durable operation ID.
 *
 * A replayed START of the active operation must match the original outlet,
 * volume, absolute deadline and initial permit (not a later renewed permit).
 * It is idempotent (no meter/expiry reset); changed intent or a different active
 * operation is rejected; after clean verified
 * termination a strictly newer operation re-arms without a blanket reset,
 * while a replay of the completed operation stays fenced. A resource lockout,
 * isolation lockout or latched physical hazard rejects START regardless of the
 * current state. Identified admissions are monotonic within the PC power
 * session: after any admitted ID, older/equal IDs (including the invalid
 * legacy ID 0 and a wrapped 64-bit value) are rejected even across
 * irr_pc_reset(). The high-water mark is volatile RAM, not reboot-persistent.
 *
 * @param pc            Controller context.
 * @param order         Requested delivery order.
 * @param operation_id  Durable operation identity (NONE for legacy).
 * @param now_us        Current monotonic time.
 * @return true when the order was accepted; false when rejected.
 */
bool irr_pc_start_op(irr_pc_t *pc, const irr_pc_order_t *order,
                     irr_operation_id_t operation_id, irr_time_us now_us);

/**
 * @brief Renew the active permit for @p duration_us from its local receipt
 *        instant.
 *
 * The resulting expiry is clamped to the order's original local run deadline.
 * Rejected (no output reactivation, no shortening) when the current permit has
 * already lapsed, the operation is terminal, the duration is non-positive, or
 * the clamped expiry would not extend the permit.
 *
 * @param pc           Controller context.
 * @param duration_us  Requested lease duration in microseconds.
 * @param now_us       Current monotonic time (local receipt instant).
 * @return true when the permit was extended; false when rejected.
 */
bool irr_pc_renew(irr_pc_t *pc, irr_time_us duration_us, irr_time_us now_us);

/**
 * @brief Operation-scoped renewal with an explicit transaction sequence.
 *
 * A stale/mismatched operation ID, zero or older sequence is rejected and never
 * affects the active permit. Sequences do not wrap. A retransmission with the
 * same sequence and duration is an idempotent duplicate: it returns true but
 * retains the original expiry (never extends on later receipt). Changing that
 * sequence's duration is a conflict, even when both requests clamp identically.
 *
 * @param pc            Controller context.
 * @param operation_id  Operation the renewal targets.
 * @param renewal_seq   Monotonic renewal transaction sequence.
 * @param duration_us   Requested lease duration in microseconds.
 * @param now_us        Current monotonic time.
 * @return true when accepted (including an idempotent duplicate); false when
 *         rejected.
 */
bool irr_pc_renew_op(irr_pc_t *pc, irr_operation_id_t operation_id,
                     uint32_t renewal_seq, irr_time_us duration_us,
                     irr_time_us now_us);

/**
 * @brief Requested terminal stop of the active operation (local/legacy API).
 *
 * No-op when no order is active; it never fabricates a terminal state.
 *
 * @param pc      Controller context.
 * @param now_us  Current monotonic time.
 */
void irr_pc_stop(irr_pc_t *pc, irr_time_us now_us);

/**
 * @brief Operation-scoped terminal stop.
 *
 * A safe idle/OFF controller fences an unseen nonzero ID in the volatile
 * high-water mark, so STOP-before-START cannot later energize that operation.
 * This changes no output, active identity, fault or completion/stop evidence.
 * Older IDs, invalid idle timestamps and uncertain/faulted terminal states are
 * refused. A mismatched ID never disturbs a live operation or advances its fence.
 * Repeated idle fencing is harmless; a strictly newer START remains eligible.
 *
 * @param pc            Controller context.
 * @param operation_id  Operation the stop targets.
 * @param now_us        Current monotonic time.
 * @return true when the stop was applied; false when rejected.
 */
bool irr_pc_stop_op(irr_pc_t *pc, irr_operation_id_t operation_id,
                    irr_time_us now_us);

/**
 * @brief Advance the controller.
 *
 * Evaluates protections, meters pulses and drives the state machine; writes
 * the commanded outputs.
 *
 * @param pc   Controller context.
 * @param in   Sampled inputs for this step.
 * @param out  Commanded outputs for this step.
 */
void irr_pc_step(irr_pc_t *pc, const irr_pc_inputs_t *in, irr_pc_outputs_t *out);

/**
 * @brief Measured dose of the active or most recently latched order.
 *
 * The value is usable only when the return value is IRR_VALIDITY_VALID;
 * otherwise @p dose_ul is IRR_OPERATION_VOLUME_UNKNOWN (never a fabricated
 * zero).
 *
 * @param pc       Controller context (may be NULL).
 * @param dose_ul  Receives the measured dose in microlitres (may be NULL).
 * @return Validity of the measured dose.
 */
irr_validity_t irr_pc_measured_dose(const irr_pc_t *pc, uint64_t *dose_ul);

#ifdef __cplusplus
}
#endif

#endif /* IRR_CONTROLLERS_PC_PC_CONTROLLER_H */
