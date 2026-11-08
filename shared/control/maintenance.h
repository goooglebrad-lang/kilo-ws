#ifndef IRR_SHARED_CONTROL_MAINTENANCE_H
#define IRR_SHARED_CONTROL_MAINTENANCE_H

/**
 * @file maintenance.h
 * @brief Maintenance operations (S14), shared C11 with explicit contexts.
 *
 * @req PC-F-003
 * @req WC-F-006
 *
 * Bounded fill/blow-out through normal actuator ownership, tank refill with
 * available-volume reconciliation and a preflight fault clear, selected service
 * counter reset with lifetime retention, and the ready-for-power-off workflow.
 * Fill volume is commissioning volume, never dose accounting; blow-out uses no
 * dose accounting at all.
 */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Service counters reported by the maintenance workflow. */
typedef struct {
    uint32_t pump_cycles;        /**< Pump start/stop cycles. */
    uint32_t valve_cycles;       /**< Valve open/close cycles. */
    uint64_t pump_runtime_s;     /**< Cumulative pump runtime, seconds. */
    uint64_t lifetime_volume_ul; /**< Cumulative consumption, never reset. */
} irr_service_counters_t;

/** @brief Active maintenance operation. */
typedef enum {
    IRR_MAINT_OP_NONE = 0,   /**< No maintenance operation active. */
    IRR_MAINT_OP_FILL = 1,   /**< Bounded fill (commissioning volume). */
    IRR_MAINT_OP_BLOWOUT = 2 /**< Bounded blow-out (no volume accounting). */
} irr_maint_op_t;

/** @brief Maintenance workflow state. */
typedef struct {
    uint64_t capacity_ul;          /**< Tank capacity. */
    uint64_t available_ul;         /**< Currently available volume. */
    uint64_t commissioned_ul;      /**< Separate commissioning volume. */
    uint64_t lifetime_consumed_ul; /**< Cumulative consumption, never reset. */

    irr_maint_op_t op;             /**< Active operation. */
    uint64_t op_applied_ul;        /**< Volume applied to the operation. */
    uint64_t op_limit_ul;          /**< Operation volume limit. */

    irr_service_counters_t counters; /**< Service counters. */

    bool stop_done;                /**< Safe stop completed. */
    bool flush_done;               /**< Durable flush completed. */
    bool ready_for_power_off;      /**< Ready-for-power-off state reached. */

    bool empty_tank_fault;         /**< Empty-tank fault latched. */
} irr_maintenance_t;

/**
 * @brief Initialise maintenance state.
 * @param m            Maintenance state.
 * @param capacity_ul  Tank capacity in microlitres.
 */
void irr_maint_init(irr_maintenance_t *m, uint64_t capacity_ul);

/**
 * @brief Begin a bounded fill/blow-out.
 * @param m         Maintenance state.
 * @param op        Operation kind.
 * @param limit_ul  Volume limit in microlitres.
 * @return          false when an operation is already active or the limit is bad.
 */
bool irr_maint_begin(irr_maintenance_t *m, irr_maint_op_t op, uint64_t limit_ul);

/**
 * @brief Apply bounded volume to the active operation.
 *
 * Fill reconciles available+commissioned (never dose accounting); blow-out is
 * bounded with no volume accounting.
 *
 * @param m          Maintenance state.
 * @param volume_ul  Volume to apply in microlitres.
 * @return           true when the volume was accepted.
 */
bool irr_maint_apply(irr_maintenance_t *m, uint64_t volume_ul);

/**
 * @brief End the active maintenance operation.
 * @param m  Maintenance state.
 */
void irr_maint_end(irr_maintenance_t *m);

/**
 * @brief Reconcile a tank refill and clear the empty-tank fault.
 *
 * Refill reconciles available volume and clears the empty-tank fault through
 * preflight; cumulative consumption is preserved (SC90).
 *
 * @param m          Maintenance state.
 * @param refill_ul  Refill volume in microlitres.
 * @return           true when the refill was accepted.
 */
bool irr_tank_refill(irr_maintenance_t *m, uint64_t refill_ul);

/**
 * @brief Reset selected service counters.
 *
 * Lifetime volume is always retained (SC92).
 *
 * @param m              Maintenance state.
 * @param reset_cycles   Reset pump/valve cycle counters.
 * @param reset_runtime  Reset pump runtime.
 */
void irr_maint_reset_counters(irr_maintenance_t *m, bool reset_cycles,
                              bool reset_runtime);

/**
 * @brief Enter ready-for-power-off after safe stop and durable flush.
 * @param m          Maintenance state.
 * @param stop_done  Whether the safe stop completed.
 * @param flush_done Whether the durable flush completed.
 * @return           true when the state was set.
 */
bool irr_maint_ready_poweroff(irr_maintenance_t *m, bool stop_done,
                              bool flush_done);

/**
 * @brief Record consumed water from normal delivery.
 * @param m          Maintenance state.
 * @param volume_ul  Consumed volume in microlitres.
 */
void irr_maint_record_consumption(irr_maintenance_t *m, uint64_t volume_ul);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_CONTROL_MAINTENANCE_H */
