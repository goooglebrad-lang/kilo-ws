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

/* Saturating unsigned add. */
static uint64_t u64_sat_add(uint64_t a, uint64_t b)
{
    if (UINT64_MAX - a < b) {
        return UINT64_MAX;
    }
    return a + b;
}

/* Saturating multiply by a uint32 scale. */
static uint64_t u64_mul_u32(uint64_t a, uint32_t b)
{
    if (b != 0u && a > UINT64_MAX / b) {
        return UINT64_MAX;
    }
    return a * b;
}

static bool telemetry_valid(const irr_telemetry_t *t)
{
    return t->quality == IRR_QUALITY_VALID;
}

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
    pc->lifetime_pulses = 0u;
    pc->dose_pulses_at_start = 0u;
    pc->flow_pulses_prev = 0u;
    pc->stop_verified = false;
    pc->resource_locked = false;
    pc->dose_complete = false;
    pc->needs_manual_intervention = false;
}

void irr_pc_reset(irr_pc_t *pc, irr_time_us now_us)
{
    (void)now_us;
    pc->state = IRR_PC_STATE_IDLE;
    pc->fault = IRR_PC_FAULT_NONE;
    pc->order_active = false;
    pc->pump_sel = IRR_PC_PUMP_MAIN;
    pc->reserve_tried = false;
    pc->stop_verified = false;
    pc->resource_locked = false;
    pc->dose_complete = false;
    pc->needs_manual_intervention = false;
}

bool irr_pc_start(irr_pc_t *pc, const irr_pc_order_t *order, irr_time_us now_us)
{
    uint64_t pulses_needed;

    if (order == NULL) {
        return false;
    }

    /* Terminal STOP / latched fault fences any new START (SC62). */
    if (pc->state == IRR_PC_STATE_STOPPED || pc->state == IRR_PC_STATE_FAULT) {
        return false;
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
    pc->order_active = true;
    pc->dose_pulses_at_start = pc->lifetime_pulses;
    pc->dose_complete = false;
    pc->stop_verified = false;
    pc->resource_locked = false;
    pc->needs_manual_intervention = false;

    if (pc->state == IRR_PC_STATE_IDLE || pc->state == IRR_PC_STATE_OFF) {
        pc->state = IRR_PC_STATE_PRIMING;
        pc->prime_started_us = now_us;
    }
    return true;
}

bool irr_pc_renew(irr_pc_t *pc, irr_time_us new_expiry, irr_time_us now_us)
{
    /* Rejected at or after expiry: expiry wins, no output reactivation (SC63). */
    if (!pc->order_active) {
        return false;
    }
    if (pc->state == IRR_PC_STATE_STOPPED || pc->state == IRR_PC_STATE_FAULT) {
        return false;
    }
    if (now_us >= pc->order.permit_expiry) {
        return false;
    }
    if (new_expiry <= now_us) {
        return false;
    }
    pc->order.permit_expiry = new_expiry;
    return true;
}

void irr_pc_stop(irr_pc_t *pc, irr_time_us now_us)
{
    if (pc->state == IRR_PC_STATE_PRIMING ||
        pc->state == IRR_PC_STATE_DELIVERING) {
        pc->state = IRR_PC_STATE_COASTING;
        pc->coast_started_us = now_us;
    } else if (pc->state == IRR_PC_STATE_IDLE ||
               pc->state == IRR_PC_STATE_OFF) {
        pc->state = IRR_PC_STATE_STOPPED;
        pc->order_active = false;
    }
}

/* Evaluate the protection lattice in priority order. Returns the first fault
 * that must stop the operation, or IRR_PC_FAULT_NONE. */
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

    /* Meter pulses. Credit only fresh, sensor-healthy deltas. */
    if (in->flow_sensor_ok && in->flow_pulses >= pc->flow_pulses_prev) {
        uint64_t delta = in->flow_pulses - pc->flow_pulses_prev;
        pc->lifetime_pulses = u64_sat_add(pc->lifetime_pulses, delta);
    }
    pc->flow_pulses_prev = in->flow_pulses;

    out->lifetime_pulses = pc->lifetime_pulses;
    out->lifetime_ul = u64_mul_u32(pc->lifetime_pulses, pc->cfg.ul_per_pulse);
    if (pc->order_active) {
        out->dose_pulses = pc->lifetime_pulses - pc->dose_pulses_at_start;
        out->dose_ul = u64_mul_u32(out->dose_pulses, pc->cfg.ul_per_pulse);
    }

    fault = evaluate_protections(pc, in);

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
        pc->state = IRR_PC_STATE_FAULT;
        pc->fault = fault;
        pc->order_active = false;
        out->state = pc->state;
        out->fault = fault;
        out->fault_latched = true;
        out->terminal_stopped = true;
        out->pump_on = false;
        out->valve_open = false;
        out->pump_sel = IRR_PC_PUMP_NONE;
        out->dose_complete = false;
        out->stop_verified = false;
        out->resource_locked = (fault == IRR_PC_FAULT_LEAK);
        out->needs_manual_intervention = (fault == IRR_PC_FAULT_ISOLATION);
        return;
    }

    /* Permit expiry is terminal: expiry wins over a late renewal (SC63). */
    if (pc->order_active && now >= pc->order.permit_expiry) {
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
            if (telemetry_valid(&in->flow_lps) && in->flow_lps.value > 0) {
                /* Sustained post-stop flow: resource locked out (SC64). */
                pc->state = IRR_PC_STATE_FAULT;
                pc->fault = IRR_PC_FAULT_LEAK;
                pc->resource_locked = true;
                pc->order_active = false;
            } else {
                pc->state = IRR_PC_STATE_STOPPED;
                pc->stop_verified = true;
                /* COMPLETE only when the metered target was reached (§5.5);
                 * a manual stop before target leaves dose_complete false. */
                pc->dose_complete = (out->dose_ul >= pc->order.volume_ul);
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
    out->dose_complete = pc->dose_complete;
    out->stop_verified = pc->stop_verified;
    out->resource_locked = pc->resource_locked;
    out->needs_manual_intervention = pc->needs_manual_intervention;
}

/*
 * C bridge for the target skeleton: exercises the controller so the linker
 * keeps it in the image and the S10 resource report measures a real footprint.
 */
int irr_pc_selfcheck(void)
{
    irr_pc_t pc;
    irr_pc_config_t cfg;
    irr_pc_config_default(&cfg);
    irr_pc_init(&pc, &cfg);
    irr_pc_reset(&pc, 0);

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
