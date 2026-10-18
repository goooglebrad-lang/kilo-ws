#ifndef IRR_SHARED_CONTROL_MAINTENANCE_H
#define IRR_SHARED_CONTROL_MAINTENANCE_H

/*
 * Maintenance operations (S14), shared C11 with explicit contexts.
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

typedef struct {
    uint32_t pump_cycles;
    uint32_t valve_cycles;
    uint64_t pump_runtime_s;
    uint64_t lifetime_volume_ul; /* cumulative consumption, never reset */
} irr_service_counters_t;

typedef enum {
    IRR_MAINT_OP_NONE = 0,
    IRR_MAINT_OP_FILL = 1,
    IRR_MAINT_OP_BLOWOUT = 2
} irr_maint_op_t;

typedef struct {
    uint64_t capacity_ul;
    uint64_t available_ul;
    uint64_t commissioned_ul;      /* separate commissioning volume */
    uint64_t lifetime_consumed_ul; /* cumulative consumption, never reset */

    irr_maint_op_t op;
    uint64_t op_applied_ul;
    uint64_t op_limit_ul;

    irr_service_counters_t counters;

    bool stop_done;
    bool flush_done;
    bool ready_for_power_off;

    bool empty_tank_fault;
} irr_maintenance_t;

void irr_maint_init(irr_maintenance_t *m, uint64_t capacity_ul);

/* Begin a bounded fill/blow-out. Returns false if already active or bad limit. */
bool irr_maint_begin(irr_maintenance_t *m, irr_maint_op_t op, uint64_t limit_ul);

/* Apply bounded volume. Fill reconciles available+commissioned (never dose
 * accounting); blow-out is bounded with no volume accounting. */
bool irr_maint_apply(irr_maintenance_t *m, uint64_t volume_ul);

void irr_maint_end(irr_maintenance_t *m);

/* Refill: reconcile available volume and clear the empty-tank fault through
 * preflight; cumulative consumption is preserved (SC90). */
bool irr_tank_refill(irr_maintenance_t *m, uint64_t refill_ul);

/* Selected counter reset: lifetime volume is retained (SC92). */
void irr_maint_reset_counters(irr_maintenance_t *m, bool reset_cycles,
                              bool reset_runtime);

/* Ready-for-power-off: safe stop + durable flush before the state is set. */
bool irr_maint_ready_poweroff(irr_maintenance_t *m, bool stop_done,
                              bool flush_done);

/* Record consumed water (normal delivery), advancing cumulative consumption. */
void irr_maint_record_consumption(irr_maintenance_t *m, uint64_t volume_ul);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_CONTROL_MAINTENANCE_H */
