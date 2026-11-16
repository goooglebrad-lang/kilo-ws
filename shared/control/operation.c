/**
 * @file operation.c
 * @brief Implementation of operation validators and browser-safe 64-bit
 *        helpers (see operation.h).
 *
 * @req SYS-T-003
 * @req SYS-T-005
 */

#include "shared/control/operation.h"

bool irr_operation_client_key_valid(const irr_operation_client_key_t *key)
{
    if (key == NULL) return false;
    for (size_t i = 0; i < sizeof(key->bytes); ++i)
        if (key->bytes[i] != 0u) return true;
    return false;
}

bool irr_operation_request_same_intent(const irr_operation_request_t *a,
                                     const irr_operation_request_t *b)
{
    return a != NULL && b != NULL && a->trigger == b->trigger &&
        a->zone_id == b->zone_id &&
        a->expected_config_revision == b->expected_config_revision &&
        a->requested_volume_ul == b->requested_volume_ul &&
        a->civil_open_epoch_s == b->civil_open_epoch_s &&
        a->civil_close_epoch_s == b->civil_close_epoch_s &&
        a->derived_window == b->derived_window &&
        ((a->derived_window && a->trigger == IRR_OP_TRIGGER_MANUAL) ||
         (a->window_start_us == b->window_start_us &&
          a->window_close_us == b->window_close_us));
}

/** @brief Validate an operation ID (non-zero). */
bool irr_operation_id_valid(irr_operation_id_t id)
{
    return id != IRR_OPERATION_ID_NONE;
}

/** @brief Validate an operation trigger value. */
bool irr_operation_trigger_valid(irr_operation_trigger_t t)
{
    return (unsigned)t <= (unsigned)IRR_OP_TRIGGER_UPDATE;
}

/** @brief Validate an operation phase value. */
bool irr_operation_phase_valid(irr_operation_phase_t p)
{
    return (unsigned)p <= (unsigned)IRR_OP_PHASE_TERMINAL;
}

/** @brief Validate an operation outcome value. */
bool irr_operation_outcome_valid(irr_operation_outcome_t o)
{
    return (unsigned)o <= (unsigned)IRR_OP_OUTCOME_UNCERTAIN;
}

/** @brief Validate an operation rejection value. */
bool irr_operation_rejection_valid(irr_operation_rejection_t r)
{
    return (unsigned)r <= (unsigned)IRR_OP_REJECT_SUSPENDED;
}

/** @brief Validate an admission request (zone, dose and window). */
bool irr_operation_request_valid(const irr_operation_request_t *r)
{
    if (r == NULL) {
        return false;
    }
    if (!irr_operation_trigger_valid(r->trigger)) {
        return false;
    }
    if (r->derived_window && (r->trigger != IRR_OP_TRIGGER_MANUAL ||
        !irr_operation_client_key_valid(&r->client_key))) return false;
    if (!irr_zone_id_valid(r->zone_id)) {
        return false;
    }
    if (r->requested_volume_ul == 0u || r->requested_volume_ul == IRR_OPERATION_VOLUME_UNKNOWN) {
        return false; /* no zero or unknown-volume request */
    }
    /* A window close must not precede its start (unless unbounded). */
    if (r->window_close_us != IRR_TIME_NEVER && r->window_start_us != IRR_TIME_NEVER &&
        r->window_close_us < r->window_start_us) {
        return false;
    }
    if ((r->window_start_us < 0 && r->window_start_us != IRR_TIME_NEVER) ||
        (r->window_close_us < 0 && r->window_close_us != IRR_TIME_NEVER) ||
        r->expiry_us < 0 || r->expiry_us == IRR_TIME_NEVER) {
        return false; /* an admission deadline is required */
    }
    if (r->civil_open_epoch_s < 0 || r->civil_close_epoch_s < 0 ||
        (r->civil_close_epoch_s == 0 && r->civil_open_epoch_s != 0) ||
        (r->civil_close_epoch_s != 0 && r->civil_close_epoch_s <= r->civil_open_epoch_s))
        return false;
    return true;
}

/** @brief Validate an operation view (ID, phase, outcome and rejection). */
bool irr_operation_view_valid(const irr_operation_view_t *v)
{
    if (v == NULL) {
        return false;
    }
    return irr_operation_id_valid(v->id) &&
           irr_operation_phase_valid(v->phase) &&
           irr_operation_outcome_valid(v->outcome) &&
           irr_operation_rejection_valid(v->rejection);
}

/** @brief Test whether a value is within 2^53 - 1 (JS-safe integer). */
bool irr_u64_fits_js_safe(uint64_t v)
{
    return v <= 9007199254740991ull; /* 2^53 - 1 */
}

/** @brief Write a decimal representation without a NUL terminator. */
size_t irr_u64_decimal(uint64_t v, char *buf, size_t cap)
{
    char tmp[20];
    size_t n = 0;
    if (v == 0u) {
        tmp[n++] = '0';
    } else {
        while (v != 0u) {
            tmp[n++] = (char)('0' + (int)(v % 10u));
            v /= 10u;
        }
    }
    if (n > cap) {
        return 0;
    }
    for (size_t i = 0; i < n; i++) {
        buf[i] = tmp[n - 1u - i];
    }
    return n;
}

/** @brief Target self-check for the operation contract. */
int irr_operation_selfcheck(void)
{
    irr_operation_request_t r = {0};
    r.trigger = IRR_OP_TRIGGER_MANUAL;
    r.zone_id = 1ull;
    r.expected_config_revision = 0u;
    r.requested_volume_ul = 5000ull;
    r.window_start_us = 0;
    r.window_close_us = IRR_TIME_NEVER;
    r.expiry_us = 1000000;
    return irr_operation_request_valid(&r) ? 0 : 1;
}
