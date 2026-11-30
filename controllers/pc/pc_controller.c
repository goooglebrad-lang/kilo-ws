/**
 * @file pc_controller.c
 * @brief Implementation of the PC local actuator and safety core (see
 *        pc_controller.h).
 * @req PC-T-004
 * @req PC-T-005
 * @req PC-T-006
 */

#include "controllers/pc/pc_controller.h"

#include <string.h>

/*
 * PC local actuator and safety core (S10).
 *
 * The controller is a pure function of (context, inputs): it reads sampled
 * telemetry, advances a dose state machine and writes bounded outputs. It never
 * actuates hardware directly and never allocates. All protection decisions use
 * the quality flags on the inputs; a symptom that depends on an invalid channel
 * is suppressed (common-cause exclusion) rather than fabricated.
 */

/** @brief Saturating unsigned add. */
static uint64_t u64_sat_add(uint64_t a, uint64_t b)
{
    if (UINT64_MAX - a < b) {
        return UINT64_MAX;
    }
    return a + b;
}

/** @brief Saturating multiply by a uint32 scale. */
static uint64_t u64_mul_u32(uint64_t a, uint32_t b)
{
    if (b != 0u && a > UINT64_MAX / b) {
        return UINT64_MAX;
    }
    return a * b;
}

/** @brief True when a telemetry sample carries the VALID quality flag. */
static bool telemetry_valid(const irr_telemetry_t *t)
{
    return t->quality == IRR_QUALITY_VALID;
}

/**
 * @brief True for physical hazards whose resolution requires external evidence.
 *
 * A blanket reset cannot prove the wet enclosure dried, the valve closed, or
 * the leak stopped, so these stay latched until boot/init.
 */
static bool fault_is_physical_hazard(irr_pc_fault_t fault)
{
    return fault == IRR_PC_FAULT_WET ||
           fault == IRR_PC_FAULT_STUCK_OPEN ||
           fault == IRR_PC_FAULT_LEAK ||
           fault == IRR_PC_FAULT_ISOLATION;
}

/**
 * @brief Fill a config with safe defaults.
 */
void irr_pc_config_default(irr_pc_config_t *cfg)
{
    cfg->ul_per_pulse = 500u;                  /* 0.5 ml per pulse */
    cfg->pressure_full_scale_pa = 600000u;     /* 6 bar */
    cfg->pressure_disagreement_permille = 50u; /* 5 % of full scale */
    cfg->max_pressure_pa = 700000u;            /* 7 bar */
    cfg->tank_low_permille = 50u;              /* 5 % */
    cfg->prime_us = 1500000u;                  /* 1.5 s */
    cfg->coast_us = 1000000u;                  /* 1 s */
    cfg->dose_guard_min_pulses = 1u;
}

/**
 * @brief Apply the given config (or defaults) and force the safe OFF state.
 */
void irr_pc_init(irr_pc_t *pc, const irr_pc_config_t *cfg)
{
    memset(pc, 0, sizeof(*pc));
    if (cfg != NULL) {
        pc->cfg = *cfg;
    } else {
        irr_pc_config_default(&pc->cfg);
    }
    pc->state = IRR_PC_STATE_OFF;
    pc->fault = IRR_PC_FAULT_NONE;
    pc->pump_sel = IRR_PC_PUMP_MAIN;
    pc->reserve_tried = false;
    pc->order_active = false;
    pc->active_operation_id = IRR_OPERATION_ID_NONE;
    pc->last_operation_id = IRR_OPERATION_ID_NONE;
    pc->last_renewal_seq = 0u;
    pc->renewal_seq_seen = false;
    pc->lifetime_pulses = 0u;
    pc->dose_pulses_at_start = 0u;
    pc->flow_pulses_prev = 0u;
    pc->dose_pulses_latched = 0u;
    pc->dose_latched = false;
    pc->flow_validity = IRR_VALIDITY_UNKNOWN;
    pc->stop_verified = false;
    pc->resource_locked = false;
    pc->dose_complete = false;
    pc->needs_manual_intervention = false;
    pc->hazard_latched = false;
}

/**
 * @brief Re-arm from a safe terminal state into IDLE.
 *
 * Refused without touching state when an order is active, a resource or
 * isolation lockout is set, a physical hazard fault is latched, or the
 * terminal stop was not verified.
 *
 */
bool irr_pc_reset(irr_pc_t *pc, irr_time_us now_us)
{
    (void)now_us;

    if (pc == NULL) {
        return false;
    }

    /* A blanket re-arm must never cancel live actuation. */
    if (pc->order_active ||
        pc->state == IRR_PC_STATE_PRIMING ||
        pc->state == IRR_PC_STATE_DELIVERING ||
        pc->state == IRR_PC_STATE_COASTING) {
        return false;
    }

    /* Physical-state hazards carry no evidence of clearance through this API,
     * so the lockout survives a reset (only boot/init clears it). */
    if (pc->resource_locked || pc->needs_manual_intervention ||
        pc->hazard_latched || fault_is_physical_hazard(pc->fault)) {
        return false;
    }

    /* A terminal stop without verified flow cessation is not a clean
     * termination; keep it fenced until boot/recovery establishes safety. */
    if (pc->state == IRR_PC_STATE_STOPPED && !pc->stop_verified) {
        return false;
    }

    pc->state = IRR_PC_STATE_IDLE;
    pc->fault = IRR_PC_FAULT_NONE;
    pc->order_active = false;
    pc->active_operation_id = IRR_OPERATION_ID_NONE;
    /* Keep last_operation_id: a local re-arm is not a new power session. The
     * admission high-water mark is RAM-only and is cleared by irr_pc_init()
     * (boot), not by this output re-arm. */
    pc->last_renewal_seq = 0u;
    pc->renewal_seq_seen = false;
    pc->pump_sel = IRR_PC_PUMP_MAIN;
    pc->reserve_tried = false;
    /* Preserve the latched dose/validity as terminal evidence until the next
     * START overwrites it. */
    pc->stop_verified = false;
    pc->resource_locked = false;
    pc->dose_complete = false;
    pc->needs_manual_intervention = false;
    pc->hazard_latched = false;
    return true;
}

/**
 * @brief Accept a delivery order on the legacy (no operation ID) path.
 */
bool irr_pc_start(irr_pc_t *pc, const irr_pc_order_t *order, irr_time_us now_us)
{
    return irr_pc_start_op(pc, order, IRR_OPERATION_ID_NONE, now_us);
}

/**
 * @brief Fenced START carrying the durable operation ID (F02/F28).
 */
bool irr_pc_start_op(irr_pc_t *pc, const irr_pc_order_t *order,
                     irr_operation_id_t operation_id, irr_time_us now_us)
{
    uint64_t pulses_needed;

    if (order == NULL || pc->cfg.ul_per_pulse == 0u ||
        order->volume_ul == 0u ||
        order->volume_ul == IRR_OPERATION_VOLUME_UNKNOWN ||
        now_us < 0 || now_us == IRR_TIME_NEVER) {
        return false;
    }

    /* Outlet must be a real manifold outlet (0..3) (F10). */
    if (order->valve_index > IRR_PC_VALVE_INDEX_MAX) {
        return false;
    }

    /* Lockouts fence START independently of the current state, so no state
     * transition or reset bookkeeping can bypass them. */
    if (pc->resource_locked || pc->needs_manual_intervention ||
        pc->hazard_latched) {
        return false;
    }

    /* Latched fault fences any new START. */
    if (pc->state == IRR_PC_STATE_FAULT) {
        return false;
    }

    /* Operation fencing (F02/F28). */
    if (pc->order_active) {
        /* A replayed START of the active operation is idempotent: accept it
         * without resetting the meter or the permit/expiry. */
        if (operation_id != IRR_OPERATION_ID_NONE &&
             operation_id == pc->active_operation_id) {
            return order->valve_index == pc->order.valve_index &&
                order->volume_ul == pc->order.volume_ul &&
                order->deadline == pc->order.deadline &&
                order->permit_expiry == pc->initial_permit_expiry;
        }
        return false; /* a different (or unknown) active order is rejected */
    }

    /* Identified admissions are monotonic within this PC power session. Once an
     * operation ID has been admitted, only a strictly newer ID may start new
     * work. This fences retries of any older operation, an immediate replay of
     * the last admitted ID, the reserved invalid ID 0 (which would otherwise
     * bypass identity on the legacy path), and a wrapped 64-bit ID. A true
     * 64-bit wrap is allocator exhaustion, not permission to reuse low IDs.
     * The high-water mark is volatile RAM: irr_pc_init()/reboot clears it, so
     * this is not reboot-persistent replay protection. */
    if (pc->last_operation_id != IRR_OPERATION_ID_NONE &&
        (operation_id == IRR_OPERATION_ID_NONE ||
         operation_id <= pc->last_operation_id)) {
        return false;
    }

    if (pc->state == IRR_PC_STATE_STOPPED) {
        if (operation_id == IRR_OPERATION_ID_NONE) {
            return false; /* legacy: a terminal STOP still fences (SC62) */
        }
        if (!(pc->stop_verified && pc->dose_complete)) {
            return false; /* uncertain stop still fences */
        }
        /* Clean verified termination: a strictly newer ID re-arms (F28). */
    }

    /* Infeasible dose: below resolution (SC71). */
    pulses_needed = order->volume_ul / pc->cfg.ul_per_pulse;
    if (pulses_needed < pc->cfg.dose_guard_min_pulses) {
        return false;
    }

    /* Beyond time budget: an already-expired deadline or permit is rejected. */
    if (order->deadline <= now_us || order->permit_expiry <= now_us) {
        return false;
    }

    pc->order = *order;
    pc->start_received_us = now_us;
    pc->initial_permit_expiry = order->permit_expiry;
    pc->last_renewal_duration_us = 0;
    pc->order_active = true;
    pc->active_operation_id = operation_id;
    pc->last_operation_id = operation_id;
    pc->last_renewal_seq = 0u;
    pc->renewal_seq_seen = false;
    pc->dose_pulses_at_start = pc->lifetime_pulses;
    pc->dose_latched = false;
    pc->flow_validity = IRR_VALIDITY_UNKNOWN;
    pc->dose_complete = false;
    pc->stop_verified = false;
    pc->resource_locked = false;
    pc->needs_manual_intervention = false;

    if (pc->state == IRR_PC_STATE_IDLE || pc->state == IRR_PC_STATE_OFF ||
        pc->state == IRR_PC_STATE_STOPPED) {
        pc->state = IRR_PC_STATE_PRIMING;
        pc->prime_started_us = now_us;
    }
    return true;
}

/**
 * @brief Operation-scoped renewal with an explicit transaction sequence.
 *
 * Rejects stale/mismatched IDs, older sequences, lapsed permits and
 * non-positive durations; a duplicate sequence is an idempotent success.
 *
 */
bool irr_pc_renew_op(irr_pc_t *pc, irr_operation_id_t operation_id,
                     uint32_t renewal_seq, irr_time_us duration_us,
                     irr_time_us now_us)
{
    irr_time_us requested_expiry;
    irr_time_us bounded_expiry;

    /* Rejected at or after expiry: expiry wins, no output reactivation (SC63). */
    if (!pc->order_active || pc->cfg.ul_per_pulse == 0u) {
        return false;
    }
    if (pc->state == IRR_PC_STATE_STOPPED || pc->state == IRR_PC_STATE_FAULT) {
        return false;
    }
    if (operation_id != pc->active_operation_id) {
        return false; /* stale/mismatched renewal; never touch this permit */
    }
    if (duration_us <= 0 || renewal_seq == 0 ||
        now_us < 0 || now_us == IRR_TIME_NEVER) {
        return false;
    }
    if (now_us >= pc->order.permit_expiry) {
        return false;
    }

    /* Renewal transactions are ordered per operation. A duplicate sequence is
     * a retransmission: accept it idempotently but retain the expiry accepted
     * when that sequence first arrived. An older sequence is stale and cannot
     * extend the permit. */
    if (pc->renewal_seq_seen) {
        if (renewal_seq == pc->last_renewal_seq) {
            return duration_us == pc->last_renewal_duration_us;
        }
        if (renewal_seq < pc->last_renewal_seq) {
            return false;
        }
    }

    /* Relative duration is measured from local receipt and can never extend the
     * run past the original local deadline. */
    requested_expiry = irr_time_add_us(now_us, duration_us);
    bounded_expiry = requested_expiry;
    if (bounded_expiry > pc->order.deadline) {
        bounded_expiry = pc->order.deadline;
    }
    if (bounded_expiry <= now_us) {
        return false;
    }
    /* A renewal only extends; a short request cannot reduce safety. */
    if (bounded_expiry > pc->order.permit_expiry) {
        pc->order.permit_expiry = bounded_expiry;
    }
    pc->last_renewal_seq = renewal_seq;
    pc->last_renewal_duration_us = duration_us;
    pc->renewal_seq_seen = true;
    return true;
}

/**
 * @brief Renew the active permit for a relative duration.
 */
bool irr_pc_renew(irr_pc_t *pc, irr_time_us duration_us, irr_time_us now_us)
{
    uint32_t renewal_seq =
        pc->renewal_seq_seen ? pc->last_renewal_seq + 1u : 1u;
    return irr_pc_renew_op(pc, pc->active_operation_id, renewal_seq,
                           duration_us, now_us);
}

/**
 * @brief Operation-scoped terminal stop.
 */
bool irr_pc_stop_op(irr_pc_t *pc, irr_operation_id_t operation_id,
                     irr_time_us now_us)
{
    if (operation_id == IRR_OPERATION_ID_NONE) return false;
    if (!pc->order_active) {
        if ((pc->state != IRR_PC_STATE_IDLE && pc->state != IRR_PC_STATE_OFF) ||
            pc->fault != IRR_PC_FAULT_NONE || pc->hazard_latched ||
            pc->resource_locked || pc->needs_manual_intervention ||
            now_us < 0 || now_us == IRR_TIME_NEVER ||
            operation_id < pc->last_operation_id) return false;
        /* STOP may precede START on the wire. Retain only the cancellation
         * fence, not an active identity or invented no-flow/dose evidence. */
        pc->last_operation_id = operation_id;
        return true;
    }
    if (operation_id != pc->active_operation_id) {
        return false; /* stale/future STOP cannot disturb a live operation */
    }
    irr_pc_stop(pc, now_us);
    return true;
}

/**
 * @brief Requested terminal stop of the active operation (local/legacy API).
 */
void irr_pc_stop(irr_pc_t *pc, irr_time_us now_us)
{
    if (pc->state == IRR_PC_STATE_PRIMING ||
        pc->state == IRR_PC_STATE_DELIVERING) {
        pc->state = IRR_PC_STATE_COASTING;
        pc->coast_started_us = now_us;
    }
    /* With no active order there is nothing to stop: do not fabricate an
     * unverified terminal STOPPED that would then fence re-arm. */
}

/**
 * @brief Evaluate the protection lattice in priority order.
 * @param pc  Controller context.
 * @param in  Sampled inputs.
 * @return The first fault that must stop the operation, or IRR_PC_FAULT_NONE.
 */
static irr_pc_fault_t evaluate_protections(const irr_pc_t *pc,
                                           const irr_pc_inputs_t *in)
{
    bool active = pc->order_active &&
                  (pc->state == IRR_PC_STATE_PRIMING ||
                   pc->state == IRR_PC_STATE_DELIVERING ||
                   pc->state == IRR_PC_STATE_COASTING);

    /* Enclosure wet is always latched, even in IDLE (SC34). */
    if (in->enclosure_wet) {
        return IRR_PC_FAULT_WET;
    }

    /* Required sensor failed while metering: abort, no volume claim (SC35). */
    if (!in->flow_sensor_ok && active) {
        return IRR_PC_FAULT_SENSOR;
    }

    /* Blockage: pump outlet pressure above trip (SC33). Checked before the
     * disagreement lattice because a hard pressure trip is the immediate stop,
     * while a sensor disagreement is a softer integrity check. */
    if ((pc->state == IRR_PC_STATE_PRIMING ||
         pc->state == IRR_PC_STATE_DELIVERING) &&
        telemetry_valid(&in->pressure_in_pa) &&
        (uint64_t)in->pressure_in_pa.value > pc->cfg.max_pressure_pa) {
        return IRR_PC_FAULT_BLOCKAGE;
    }

    /* Pressure disagreement > threshold. Common-cause excluded: requires both
     * sensors valid, so a single bad channel cannot trip it (SC36, SC65). */
    if (telemetry_valid(&in->pressure_in_pa) &&
        telemetry_valid(&in->pressure_out_pa)) {
        int64_t a = (int64_t)in->pressure_in_pa.value;
        int64_t b = (int64_t)in->pressure_out_pa.value;
        int64_t diff = (a > b) ? (a - b) : (b - a);
        uint64_t fs = pc->cfg.pressure_full_scale_pa;
        if (fs != 0u) {
            uint64_t diff_scaled = (uint64_t)diff * 1000u;
            uint64_t trip_scaled = fs * pc->cfg.pressure_disagreement_permille;
            if (diff_scaled > trip_scaled) {
                return IRR_PC_FAULT_PRESSURE;
            }
        }
    }

    /* Empty tank: inhibit start or bounded stop (SC31). */
    if (active && telemetry_valid(&in->tank_level) &&
        in->tank_level.value < (int32_t)pc->cfg.tank_low_permille) {
        return IRR_PC_FAULT_EMPTY_TANK;
    }

    /* Isolation unavailable in standalone while a delivery is active (SC72):
     * lock out rather than claim a stopped-flow state we cannot verify. */
    if (active && in->standalone_mode && !in->isolation_available) {
        return IRR_PC_FAULT_ISOLATION;
    }

    /* Stuck closed: valve open, pump running, no flow and no pressure build
     * (SC38). Distinguished from blockage by low pressure. */
    if (pc->state == IRR_PC_STATE_DELIVERING &&
        telemetry_valid(&in->flow_lps) && in->flow_lps.value <= 0 &&
        telemetry_valid(&in->pressure_in_pa) &&
        (uint64_t)in->pressure_in_pa.value < pc->cfg.max_pressure_pa) {
        return IRR_PC_FAULT_STUCK_CLOSED;
    }

    /* Stuck open: downstream VC still open with unintended flow while we have
     * commanded the valve closed (SC37). */
    if (pc->state == IRR_PC_STATE_COASTING && in->vc_open &&
        telemetry_valid(&in->flow_lps) && in->flow_lps.value > 0) {
        return IRR_PC_FAULT_STUCK_OPEN;
    }

    return IRR_PC_FAULT_NONE;
}

/**
 * @brief Advance the controller: protections, metering and state machine.
 */
void irr_pc_step(irr_pc_t *pc, const irr_pc_inputs_t *in, irr_pc_outputs_t *out)
{
    irr_time_us now = in->now_us;
    irr_pc_fault_t fault;

    memset(out, 0, sizeof(*out));
    out->pump_sel = IRR_PC_PUMP_NONE;
    out->state = pc->state;
    out->fault = pc->fault;
    out->fault_latched = false;
    out->terminal_stopped = false;

    /* Validity is accumulated for the whole operation and never restored by a
     * later healthy sample. It stays latched with the measured dose after the
     * operation terminates; only a reset or a new operation clears it. */
    if (pc->order_active) {
        if (!in->flow_sensor_ok) {
            pc->flow_validity = IRR_VALIDITY_INVALID;
        } else if (pc->flow_validity == IRR_VALIDITY_UNKNOWN) {
            pc->flow_validity = IRR_VALIDITY_VALID;
        }
    }

    /* Meter pulses. Credit only fresh, sensor-healthy deltas. */
    if (in->flow_sensor_ok && in->flow_pulses >= pc->flow_pulses_prev) {
        uint64_t delta = in->flow_pulses - pc->flow_pulses_prev;
        if (delta > UINT64_MAX - pc->lifetime_pulses) {
            pc->lifetime_pulses_overflow = true;
        }
        pc->lifetime_pulses = u64_sat_add(pc->lifetime_pulses, delta);
    }
    pc->flow_pulses_prev = in->flow_pulses;

    out->lifetime_pulses = pc->lifetime_pulses;
    out->lifetime_ul = u64_mul_u32(pc->lifetime_pulses, pc->cfg.ul_per_pulse);
    if (pc->order_active) {
        out->dose_pulses = pc->lifetime_pulses - pc->dose_pulses_at_start;
        out->dose_ul = u64_mul_u32(out->dose_pulses, pc->cfg.ul_per_pulse);
    } else if (pc->dose_latched) {
        /* Preserve the metered dose of the just-completed order (F11). */
        out->dose_pulses = pc->dose_pulses_latched;
        out->dose_ul = u64_mul_u32(out->dose_pulses, pc->cfg.ul_per_pulse);
    }

    /* Saturation is not measured volume. Once the pulse accumulator loses
     * precision, later orders cannot recover metering merely by re-basing it. */
    if (pc->order_active &&
        (pc->lifetime_pulses_overflow ||
         out->dose_ul == IRR_OPERATION_VOLUME_UNKNOWN)) {
        pc->flow_validity = IRR_VALIDITY_INVALID;
        pc->dose_complete = false;
    }

    fault = evaluate_protections(pc, in);
    if (fault == IRR_PC_FAULT_NONE && pc->order_active &&
        pc->flow_validity == IRR_VALIDITY_INVALID) {
        fault = IRR_PC_FAULT_SENSOR;
    }

    /* Verified pump failure: one reserve attempt, never on a flow/pressure
     * symptom (SC28, SC29, SC61, SC65). */
    if (fault == IRR_PC_FAULT_NONE && pc->order_active &&
        (pc->state == IRR_PC_STATE_PRIMING ||
         pc->state == IRR_PC_STATE_DELIVERING)) {
        if (in->main_pump_failed && pc->pump_sel == IRR_PC_PUMP_MAIN) {
            if (in->reserve_pump_installed && !in->reserve_pump_failed &&
                !pc->reserve_tried) {
                pc->pump_sel = IRR_PC_PUMP_RESERVE;
                pc->reserve_tried = true;
            } else {
                fault = IRR_PC_FAULT_PUMP;
            }
        } else if (in->reserve_pump_failed &&
                   pc->pump_sel == IRR_PC_PUMP_RESERVE) {
            fault = IRR_PC_FAULT_PUMP;
        }
    }

    if (fault != IRR_PC_FAULT_NONE) {
        if (pc->order_active) {
            pc->dose_pulses_latched = out->dose_pulses;
            pc->dose_latched = true;
        }
        pc->state = IRR_PC_STATE_FAULT;
        pc->fault = fault;
        pc->order_active = false;
        /* Hazardous faults latch a lockout in the context so it cannot be
         * mistaken for a clearable ordinary fault on a later step. Never clear
         * an existing lockout here: a later unrelated fault must not launder
         * the physical hazard into a resettable state. */
        if (fault_is_physical_hazard(fault)) {
            pc->hazard_latched = true;
        }
        if (fault == IRR_PC_FAULT_LEAK) {
            pc->resource_locked = true;
        }
        if (fault == IRR_PC_FAULT_ISOLATION) {
            pc->needs_manual_intervention = true;
        }
        out->state = pc->state;
        out->fault = fault;
        out->fault_latched = true;
        out->terminal_stopped = true;
        out->pump_on = false;
        out->valve_open = false;
        out->pump_sel = IRR_PC_PUMP_NONE;
        out->dose_complete = false;
        out->stop_verified = false;
        out->resource_locked = pc->resource_locked;
        out->needs_manual_intervention = pc->needs_manual_intervention;
        return;
    }

    /* Permit expiry is terminal: expiry wins over a late renewal (SC63). */
    if (pc->order_active && now >= pc->order.permit_expiry) {
        pc->dose_pulses_latched = out->dose_pulses;
        pc->dose_latched = true;
        pc->state = IRR_PC_STATE_STOPPED;
        pc->order_active = false;
        out->state = pc->state;
        out->terminal_stopped = true;
        out->pump_on = false;
        out->valve_open = false;
        out->pump_sel = IRR_PC_PUMP_NONE;
        return;
    }

    /* Deadline exceeded mid-delivery: bounded time-fault stop. */
    if (pc->order_active && now >= pc->order.deadline &&
        (pc->state == IRR_PC_STATE_PRIMING ||
         pc->state == IRR_PC_STATE_DELIVERING ||
         pc->state == IRR_PC_STATE_COASTING)) {
        pc->dose_pulses_latched = out->dose_pulses;
        pc->dose_latched = true;
        pc->state = IRR_PC_STATE_STOPPED;
        pc->order_active = false;
        out->state = pc->state;
        out->terminal_stopped = true;
        out->pump_on = false;
        out->valve_open = false;
        out->pump_sel = IRR_PC_PUMP_NONE;
        return;
    }

    /* State machine advancement. */
    switch (pc->state) {
    case IRR_PC_STATE_OFF:
        out->pump_on = false;
        out->valve_open = false;
        break;

    case IRR_PC_STATE_IDLE:
        out->pump_on = false;
        out->valve_open = false;
        break;

    case IRR_PC_STATE_PRIMING:
        out->pump_on = true;
        if (now - pc->prime_started_us >= pc->cfg.prime_us) {
            pc->state = IRR_PC_STATE_DELIVERING;
            out->valve_open = true;
        } else {
            out->valve_open = false;
        }
        break;

    case IRR_PC_STATE_DELIVERING:
        out->pump_on = true;
        out->valve_open = true;
        if (out->dose_ul >= pc->order.volume_ul) {
            pc->state = IRR_PC_STATE_COASTING;
            pc->coast_started_us = now;
            out->pump_on = false;
            out->valve_open = false;
        }
        break;

    case IRR_PC_STATE_COASTING:
        out->pump_on = false;
        out->valve_open = false;
        if (now - pc->coast_started_us >= pc->cfg.coast_us) {
            if (!telemetry_valid(&in->flow_lps)) {
                /* No valid flow sample: cessation is unproven. Terminate
                 * without claiming a verified stop so reset stays fenced. */
                pc->dose_pulses_latched = out->dose_pulses;
                pc->dose_latched = true;
                pc->state = IRR_PC_STATE_STOPPED;
                pc->stop_verified = false;
                pc->dose_complete = false;
                pc->order_active = false;
            } else if (in->flow_lps.value > 0) {
                /* Sustained post-stop flow: resource locked out (SC64). */
                pc->dose_pulses_latched = out->dose_pulses;
                pc->dose_latched = true;
                pc->state = IRR_PC_STATE_FAULT;
                pc->fault = IRR_PC_FAULT_LEAK;
                pc->resource_locked = true;
                pc->hazard_latched = true;
                pc->order_active = false;
            } else {
                /* Only valid zero/no-flow telemetry proves the stop. */
                pc->dose_pulses_latched = out->dose_pulses;
                pc->dose_latched = true;
                pc->state = IRR_PC_STATE_STOPPED;
                pc->stop_verified = true;
                /* COMPLETE only when the metered target was reached (§5.5);
                 * a manual stop before target leaves dose_complete false. */
                pc->dose_complete =
                    pc->flow_validity == IRR_VALIDITY_VALID &&
                    out->dose_ul != IRR_OPERATION_VOLUME_UNKNOWN &&
                    out->dose_ul >= pc->order.volume_ul;
                pc->order_active = false;
            }
        }
        break;

    case IRR_PC_STATE_STOPPED:
    case IRR_PC_STATE_FAULT:
        out->pump_on = false;
        out->valve_open = false;
        break;
    }

    out->state = pc->state;
    out->fault = pc->fault;
    out->terminal_stopped = (pc->state == IRR_PC_STATE_STOPPED);
    out->fault_latched = (pc->state == IRR_PC_STATE_FAULT);
    out->pump_sel = out->pump_on ? pc->pump_sel : IRR_PC_PUMP_NONE;
    /* Expose the active order's outlet so the actuator drives the correct
     * manifold valve, not a shared one (F10). */
    out->valve_index = pc->order_active ? pc->order.valve_index : 0u;
    out->dose_complete = pc->dose_complete;
    out->stop_verified = pc->stop_verified;
    out->resource_locked = pc->resource_locked;
    out->needs_manual_intervention = pc->needs_manual_intervention;
}

/**
 * @brief Measured dose of the active or most recently latched order.
 *         return is IRR_VALIDITY_VALID.
 */
irr_validity_t irr_pc_measured_dose(const irr_pc_t *pc, uint64_t *dose_ul)
{
    uint64_t dose;
    irr_validity_t validity;

    if (pc == NULL) {
        if (dose_ul != NULL) {
            *dose_ul = IRR_OPERATION_VOLUME_UNKNOWN;
        }
        return IRR_VALIDITY_UNKNOWN;
    }

    if (pc->order_active) {
        dose = u64_mul_u32(pc->lifetime_pulses - pc->dose_pulses_at_start,
                           pc->cfg.ul_per_pulse);
        validity = pc->flow_validity;
    } else if (pc->dose_latched) {
        dose = u64_mul_u32(pc->dose_pulses_latched, pc->cfg.ul_per_pulse);
        validity = pc->flow_validity;
    } else {
        dose = IRR_OPERATION_VOLUME_UNKNOWN;
        validity = IRR_VALIDITY_UNKNOWN;
    }

    if ((pc->order_active || pc->dose_latched) &&
        (dose == IRR_OPERATION_VOLUME_UNKNOWN ||
         (pc->order_active && pc->lifetime_pulses_overflow))) {
        validity = IRR_VALIDITY_INVALID;
    }
    if (validity != IRR_VALIDITY_VALID) {
        dose = IRR_OPERATION_VOLUME_UNKNOWN;
    }
    if (dose_ul != NULL) {
        *dose_ul = dose;
    }
    return validity;
}

/**
 * @brief C bridge for the target skeleton: exercise the controller.
 *
 * Keeps the controller in the image and gives the S10 resource report a real
 * footprint.
 *
 */
int irr_pc_selfcheck(void)
{
    irr_pc_t pc;
    irr_pc_config_t cfg;
    irr_pc_config_default(&cfg);
    irr_pc_init(&pc, &cfg);
    if (!irr_pc_reset(&pc, 0)) {
        return 1;
    }

    irr_pc_order_t order;
    order.valve_index = 0;
    order.volume_ul = 5000;
    order.deadline = 1000000;
    order.permit_expiry = 1000000;
    if (!irr_pc_start(&pc, &order, 0)) {
        return 1;
    }

    irr_pc_inputs_t in;
    memset(&in, 0, sizeof(in));
    in.pressure_in_pa.value = 300000;
    in.pressure_in_pa.quality = IRR_QUALITY_VALID;
    in.pressure_out_pa.value = 300000;
    in.pressure_out_pa.quality = IRR_QUALITY_VALID;
    in.flow_lps.value = 500;
    in.flow_lps.scale = -3;
    in.flow_lps.quality = IRR_QUALITY_VALID;
    in.tank_level.value = 1000;
    in.tank_level.quality = IRR_QUALITY_VALID;
    in.flow_sensor_ok = true;
    in.reserve_pump_installed = true;
    in.isolation_available = true;
    in.isolation_verified = true;
    in.now_us = 0;

    irr_pc_outputs_t out;
    irr_pc_step(&pc, &in, &out);
    return out.fault_latched ? 1 : 0;
}
