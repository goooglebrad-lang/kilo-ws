/**
 * @file vc_controller.c
 * @brief Implementation of the VC valve controller core (see vc_controller.h).
 * @req VC-T-001
 * @req VC-T-002
 * @req VC-T-003
 * @req VC-F-001
 */

#include "controllers/vc/vc_controller.h"

#include <string.h>

/*
 * VC valve controller core (S11).
 *
 * The controller is a pure function of (context, inputs). Position feedback and
 * electrical diagnostics are optional and quality-carrying; an unsupported
 * check is reported explicitly (no mechanical confirmation, no mismatch claim)
 * rather than fabricated as PASS.
 */

/**
 * @brief Fill a config with safe defaults.
 */
void irr_vc_config_default(irr_vc_config_t *cfg)
{
    cfg->address = 1u;
    cfg->open_timeout_us = 500000u;   /* 500 ms */
    cfg->close_timeout_us = 500000u;  /* 500 ms */
    cfg->identify_window_us = 3000000u; /* 3 s */
}

/**
 * @brief Apply the given config (or defaults) and force the safe OFF state.
 */
void irr_vc_init(irr_vc_t *vc, const irr_vc_config_t *cfg)
{
    memset(vc, 0, sizeof(*vc));
    if (cfg != NULL) {
        vc->cfg = *cfg;
    } else {
        irr_vc_config_default(&vc->cfg);
    }
    vc->address = vc->cfg.address;
    vc->state = IRR_VC_STATE_OFF;
    vc->fault = IRR_VC_FAULT_NONE;
    vc->lease_expiry_us = 0;
    vc->cycles_this_boot = 0u;
    vc->open_us_this_boot = 0u;
    vc->identify_until_us_set = false;
}

/**
 * @brief Boot from the loaded identity.
 */
void irr_vc_boot(irr_vc_t *vc, uint32_t address, uint32_t boot_count)
{
    vc->address = address;
    vc->boot_count = boot_count;
    vc->state = IRR_VC_STATE_IDLE;
    vc->fault = IRR_VC_FAULT_NONE;
    vc->cycles_this_boot = 0u;
    vc->open_us_this_boot = 0u;
    vc->lease_expiry_us = 0;
    vc->open_started_us = 0;
    vc->identify_until_us_set = false;
    vc->operation_id = 0;
    vc->hard_deadline_us = 0;
    vc->initial_lease_us = 0;
    vc->max_total_us = 0;
    vc->renewal_seq = 0;
    vc->renewal_lease_us = 0;
}

/**
 * @brief Re-arm from FAULT into IDLE (valve de-energized).
 * @note Per-boot counters persist across a fault reset.
 */
void irr_vc_reset(irr_vc_t *vc)
{
    vc->state = IRR_VC_STATE_IDLE;
    vc->fault = IRR_VC_FAULT_NONE;
    vc->lease_expiry_us = 0;
    vc->identify_until_us_set = false;
    /* Per-boot counters persist across a fault reset. */
}

static void account_energized(irr_vc_t *vc, irr_time_us now_us)
{
    if (vc->open_started_us >= 0 && now_us > vc->open_started_us) {
        if (vc->state == IRR_VC_STATE_OPENING || vc->state == IRR_VC_STATE_OPEN) {
            uint64_t total = vc->open_us_this_boot +
                (uint64_t)(now_us - vc->open_started_us);
            vc->open_us_this_boot = total < vc->open_us_this_boot
                                   ? UINT64_MAX : total;
        }
        vc->open_started_us = now_us;
    }
}

static void close_valve(irr_vc_t *vc, irr_time_us now_us)
{
    /* Count the output held until this command, not inferred mechanical time. */
    account_energized(vc, now_us);
    if (vc->state == IRR_VC_STATE_OPENING || vc->state == IRR_VC_STATE_OPEN) {
        vc->state = IRR_VC_STATE_CLOSING;
        vc->transition_started_us = now_us;
    }
    vc->lease_expiry_us = 0;
}

void irr_vc_expire(irr_vc_t *vc, irr_time_us now_us)
{
    if (vc->lease_expiry_us != 0 &&
        (now_us >= vc->lease_expiry_us ||
         (vc->operation_id != 0 && now_us >= vc->hard_deadline_us))) {
        close_valve(vc, now_us);
    }
}

static bool valid_duration(uint64_t duration, irr_time_us now_us)
{
    return now_us >= 0 && duration != 0 &&
           duration <= (uint64_t)(INT64_MAX - now_us);
}

irr_vc_result_t irr_vc_open_op(irr_vc_t *vc, uint32_t target,
    uint64_t operation_id, uint64_t lease_us, uint64_t max_total_us,
    irr_time_us now_us)
{
    irr_vc_expire(vc, now_us);
    if (target != vc->address || operation_id == 0 ||
        !valid_duration(lease_us, now_us) ||
        !valid_duration(max_total_us, now_us)) {
        return IRR_VC_RESULT_INVALID;
    }
    if (operation_id < vc->operation_id) {
        return IRR_VC_RESULT_STALE;
    }
    if (operation_id == vc->operation_id) {
        if (vc->initial_lease_us == 0) {
            return IRR_VC_RESULT_STALE; /* CLOSE arrived before OPEN. */
        }
        if (lease_us != vc->initial_lease_us || max_total_us != vc->max_total_us) {
            return IRR_VC_RESULT_CONFLICT;
        }
        return vc->lease_expiry_us != 0 ? IRR_VC_RESULT_DUPLICATE
                                        : IRR_VC_RESULT_STALE;
    }
    if (vc->state == IRR_VC_STATE_FAULT) {
        return IRR_VC_RESULT_FAULT;
    }
    if (vc->lease_expiry_us != 0 || vc->state != IRR_VC_STATE_IDLE) {
        return IRR_VC_RESULT_CONFLICT;
    }
    vc->operation_id = operation_id;
    vc->initial_lease_us = lease_us;
    vc->max_total_us = max_total_us;
    vc->hard_deadline_us = now_us + (irr_time_us)max_total_us;
    vc->lease_expiry_us = now_us + (irr_time_us)(lease_us < max_total_us
                                                ? lease_us : max_total_us);
    vc->renewal_seq = 0;
    vc->renewal_lease_us = 0;
    account_energized(vc, now_us);
    vc->state = IRR_VC_STATE_OPENING;
    vc->transition_started_us = now_us;
    return IRR_VC_RESULT_APPLIED;
}

irr_vc_result_t irr_vc_renew_op(irr_vc_t *vc, uint32_t target,
    uint64_t operation_id, uint32_t renewal_seq, uint64_t lease_us,
    irr_time_us now_us)
{
    irr_vc_expire(vc, now_us);
    if (target != vc->address || operation_id == 0 || renewal_seq == 0 ||
        !valid_duration(lease_us, now_us)) {
        return IRR_VC_RESULT_INVALID;
    }
    if (operation_id != vc->operation_id || vc->lease_expiry_us == 0) {
        return IRR_VC_RESULT_STALE;
    }
    if (vc->state == IRR_VC_STATE_FAULT) {
        return IRR_VC_RESULT_FAULT;
    }
    if (renewal_seq < vc->renewal_seq) {
        return IRR_VC_RESULT_STALE;
    }
    if (renewal_seq == vc->renewal_seq) {
        return lease_us == vc->renewal_lease_us ? IRR_VC_RESULT_DUPLICATE
                                               : IRR_VC_RESULT_CONFLICT;
    }
    irr_time_us expiry = now_us + (irr_time_us)lease_us;
    vc->lease_expiry_us = expiry < vc->hard_deadline_us
                         ? expiry : vc->hard_deadline_us;
    vc->renewal_seq = renewal_seq;
    vc->renewal_lease_us = lease_us;
    return IRR_VC_RESULT_APPLIED;
}

irr_vc_result_t irr_vc_close_op(irr_vc_t *vc, uint32_t target,
    uint64_t operation_id, irr_time_us now_us)
{
    irr_vc_expire(vc, now_us);
    if (target != vc->address || operation_id == 0 || now_us < 0) {
        return IRR_VC_RESULT_INVALID;
    }
    if (operation_id != vc->operation_id) {
        if (operation_id > vc->operation_id && vc->lease_expiry_us == 0 &&
            vc->state == IRR_VC_STATE_IDLE) {
            /* A reordered CLOSE may fence an unseen OPEN, but never replaces
             * an unrelated live operation or clears a fault. */
            vc->operation_id = operation_id;
            vc->initial_lease_us = 0;
            vc->max_total_us = 0;
            vc->hard_deadline_us = 0;
            vc->renewal_seq = 0;
            vc->renewal_lease_us = 0;
            return IRR_VC_RESULT_APPLIED;
        }
        return IRR_VC_RESULT_STALE;
    }
    if (vc->lease_expiry_us == 0) {
        return IRR_VC_RESULT_DUPLICATE;
    }
    close_valve(vc, now_us);
    return IRR_VC_RESULT_APPLIED;
}

/** Local unkeyed API retained for existing fixtures, never wire actuation. */
bool irr_vc_command(irr_vc_t *vc, uint32_t target, irr_vc_command_kind_t cmd,
                    irr_time_us arg, irr_time_us now_us)
{
    irr_vc_expire(vc, now_us);
    if (now_us < 0 || (vc->operation_id != 0 &&
        (cmd == IRR_VC_CMD_OPEN || cmd == IRR_VC_CMD_RENEW))) {
        return false;
    }
    /* Addressed only: commands for another VC are ignored. */
    if (target != vc->address) {
        return false;
    }

    switch (cmd) {
    case IRR_VC_CMD_OPEN:
        /* A malformed (zero/negative) lease is rejected. */
        if (arg <= 0 || !valid_duration((uint64_t)arg, now_us)) {
            return false;
        }
        if (vc->state == IRR_VC_STATE_FAULT) {
            return false;
        }
        account_energized(vc, now_us);
        vc->state = IRR_VC_STATE_OPENING;
        vc->transition_started_us = now_us;
        vc->lease_expiry_us = now_us + arg;
        return true;

    case IRR_VC_CMD_CLOSE:
        if (vc->state == IRR_VC_STATE_FAULT) {
            return false;
        }
        close_valve(vc, now_us);
        return true;

    case IRR_VC_CMD_RENEW:
        /* Stale/duplicate renewal: rejected once the lease has lapsed (SC63). */
        if (arg <= 0 || !valid_duration((uint64_t)arg, now_us) ||
            vc->lease_expiry_us == 0) {
            return false;
        }
        if (now_us >= vc->lease_expiry_us) {
            return false;
        }
        if (vc->state == IRR_VC_STATE_FAULT) {
            return false;
        }
        /* Absolute (not additive) extension: idempotent for a retransmitted
         * renewal, and bounded by the requested window. */
        vc->lease_expiry_us = now_us + arg;
        return true;

    case IRR_VC_CMD_STOP:
        close_valve(vc, now_us);
        return true;

    case IRR_VC_CMD_IDENTIFY:
        vc->identify_until_us = irr_time_add_us(now_us, vc->cfg.identify_window_us);
        vc->identify_until_us_set = true;
        return true;

    default:
        return false;
    }
}

/**
 * @brief Advance the controller: lease expiry, diagnostics and transitions.
 */
void irr_vc_step(irr_vc_t *vc, const irr_vc_inputs_t *in, irr_vc_outputs_t *out)
{
    irr_time_us now = in->now_us;

    memset(out, 0, sizeof(*out));
    out->state = vc->state;
    out->fault = vc->fault;
    out->fault_latched = false;
    out->mechanical_open = false;
    out->mechanical_mismatch = false;
    out->identify_active = false;

    bool energized = (vc->state == IRR_VC_STATE_OPENING ||
                      vc->state == IRR_VC_STATE_OPEN);

    account_energized(vc, now);

    /* Bounded LED identification window. */
    if (vc->identify_until_us_set) {
        if (now < vc->identify_until_us) {
            out->identify_active = true;
        } else {
            vc->identify_until_us_set = false;
        }
    }

    /* Electrical diagnostics: a missing electrical sensor is a SENSOR fault, a
     * bad measurement is a COIL fault. Only checked while energized. */
    if (energized) {
        if (in->coil_current_ma.quality == IRR_QUALITY_INVALID ||
            in->supply_mv.quality == IRR_QUALITY_INVALID) {
            vc->state = IRR_VC_STATE_FAULT;
            vc->fault = IRR_VC_FAULT_SENSOR;
        } else if (!in->coil_ok || !in->supply_ok) {
            vc->state = IRR_VC_STATE_FAULT;
            vc->fault = IRR_VC_FAULT_COIL;
        }
    }

    /* Expiry preserves a fault latch and the operation replay fence. */
    irr_vc_expire(vc, now);

    /* State machine transitions. */
    switch (vc->state) {
    case IRR_VC_STATE_OFF:
        out->valve_energized = false;
        out->valve_open = false;
        break;

    case IRR_VC_STATE_IDLE:
        out->valve_energized = false;
        out->valve_open = false;
        break;

    case IRR_VC_STATE_OPENING:
        out->valve_energized = true;
        out->valve_open = true;
        if (!in->feedback_supported) {
            vc->state = IRR_VC_STATE_OPEN;
        } else if (in->open_feedback) {
            vc->state = IRR_VC_STATE_OPEN;
            vc->cycles_this_boot++; /* activation counted on confirmed open */
        } else if (now - vc->transition_started_us >= vc->cfg.open_timeout_us) {
            vc->state = IRR_VC_STATE_FAULT;
            vc->fault = IRR_VC_FAULT_STUCK;
        }
        break;

    case IRR_VC_STATE_OPEN:
        out->valve_energized = true;
        out->valve_open = true;
        if (in->feedback_supported && in->closed_feedback) {
            vc->state = IRR_VC_STATE_FAULT;
            vc->fault = IRR_VC_FAULT_STUCK;
        }
        break;

    case IRR_VC_STATE_CLOSING:
        out->valve_energized = false;
        out->valve_open = false;
        if (!in->feedback_supported) {
            vc->state = IRR_VC_STATE_IDLE;
        } else if (in->closed_feedback) {
            vc->state = IRR_VC_STATE_IDLE;
        } else if (now - vc->transition_started_us >= vc->cfg.close_timeout_us) {
            vc->state = IRR_VC_STATE_FAULT;
            vc->fault = IRR_VC_FAULT_STUCK;
        }
        break;

    case IRR_VC_STATE_FAULT:
        out->valve_energized = false;
        out->valve_open = false;
        break;
    }

    /* Commanded vs sensed distinction. */
    if (vc->state == IRR_VC_STATE_FAULT) {
        /* Any fault (including an in-transition stuck fault) leaves the valve
         * de-energized. */
        out->valve_energized = false;
        out->valve_open = false;
        vc->lease_expiry_us = 0;
    }
    if (in->feedback_supported) {
        out->mechanical_open = in->open_feedback;
        out->mechanical_mismatch =
            (out->valve_open != out->mechanical_open);
    }

    out->state = vc->state;
    out->fault = vc->fault;
    out->fault_latched = (vc->state == IRR_VC_STATE_FAULT);
    out->lease_active = (vc->lease_expiry_us != 0 && now < vc->lease_expiry_us);
    out->cycles_this_boot = vc->cycles_this_boot;
    out->open_us_this_boot = vc->open_us_this_boot;

    if (out->identify_active) {
        out->led = IRR_VC_LED_IDENTIFY;
    } else if (vc->state == IRR_VC_STATE_FAULT) {
        out->led = IRR_VC_LED_FAULT;
    } else if (out->valve_energized) {
        out->led = IRR_VC_LED_ON;
    } else {
        out->led = IRR_VC_LED_OFF;
    }
}

/* ------------------------------------------------------------------------- */
/* Identity persistence                                                       */
/* ------------------------------------------------------------------------- */

/** @brief Store a 32-bit value in little-endian byte order. */
static void put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF);
    p[3] = (uint8_t)((v >> 24) & 0xFF);
}

/** @brief Load a little-endian 32-bit value. */
static uint32_t get_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/**
 * @brief Pack the identity blob (8 bytes).
 */
uint16_t irr_vc_identity_pack(uint8_t out[8], uint32_t address, uint32_t boot_count)
{
    put_u32(&out[0], address);
    put_u32(&out[4], boot_count);
    return 8u;
}

/**
 * @brief Unpack the identity blob (8 bytes).
 */
bool irr_vc_identity_unpack(const uint8_t in[8], uint32_t *address,
                            uint32_t *boot_count)
{
    if (address != NULL) {
        *address = get_u32(&in[0]);
    }
    if (boot_count != NULL) {
        *boot_count = get_u32(&in[4]);
    }
    return true;
}

/**
 * @brief Bind the identity to a two-slot store at the given slot offsets.
 */
void irr_vc_identity_init(irr_vc_identity_t *id, irr_media_t *media,
                          uint32_t slot_a_off, uint32_t slot_b_off,
                          uint32_t default_address)
{
    irr_config_store_init(&id->store, media, slot_a_off, slot_b_off);
    id->address = default_address;
    id->boot_count = 0u;
    id->loaded = false;
}

/**
 * @brief Load the persisted identity; falls back to default_address and
 *        boot_count 0.
 */
void irr_vc_identity_load(irr_vc_identity_t *id)
{
    if (irr_config_store_recover(&id->store) == 0) {
        uint8_t data[8];
        uint16_t len = 0;
        if (irr_config_store_load(&id->store, NULL, data, sizeof(data), &len) == 0 &&
            len == 8u) {
            irr_vc_identity_unpack(data, &id->address, &id->boot_count);
            id->loaded = true;
            return;
        }
    }
    /* No valid slot: fall back to the default address and boot_count 0. */
    id->loaded = false;
}

/**
 * @brief Commit the current identity (one two-slot write).
 */
int irr_vc_identity_commit(irr_vc_identity_t *id)
{
    uint8_t data[8];
    irr_vc_identity_pack(data, id->address, id->boot_count);
    return irr_config_store_commit(&id->store, 1u, data, 8u);
}

/**
 * @brief C bridge for the target skeleton: exercise the valve logic and a
 *        persisted identity round-trip.
 *
 * Keeps both in the image and gives the S11 resource report a real footprint.
 * The static backing stands in for the external FRAM (no MCU SRAM is actually
 * reserved by the product).
 *
 */
int irr_vc_selfcheck(void)
{
    irr_vc_t vc;
    irr_vc_config_t cfg;
    irr_vc_config_default(&cfg);
    irr_vc_init(&vc, &cfg);
    irr_vc_boot(&vc, 1, 0);

    if (!irr_vc_command(&vc, 1, IRR_VC_CMD_OPEN, 1000000, 0)) {
        return 1;
    }

    irr_vc_inputs_t in;
    memset(&in, 0, sizeof(in));
    in.feedback_supported = true;
    in.open_feedback = true;
    in.closed_feedback = false;
    in.coil_current_ma.quality = IRR_QUALITY_VALID;
    in.coil_ok = true;
    in.supply_mv.quality = IRR_QUALITY_VALID;
    in.supply_ok = true;
    in.now_us = 0;

    irr_vc_outputs_t out;
    irr_vc_step(&vc, &in, &out);
    if (out.state != IRR_VC_STATE_OPEN) {
        return 1;
    }

    static uint8_t backing[IRR_CONFIG_SLOT_SIZE * 2];
    irr_media_t media;
    irr_media_init(&media, IRR_MEDIA_FRAM, backing, sizeof(backing), 1);
    irr_vc_identity_t id;
    irr_vc_identity_init(&id, &media, 0, IRR_CONFIG_SLOT_SIZE, 1);
    irr_vc_identity_load(&id);
    id.boot_count = 1;
    return irr_vc_identity_commit(&id) == 0 ? 0 : 1;
}
