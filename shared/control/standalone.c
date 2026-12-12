/**
 * @file standalone.c
 * @brief Implementation of the standalone PC program and mode handover
 *        (see standalone.h).
 *
 * @req PC-F-002
 */

#include "shared/control/standalone.h"
#include "shared/control/operation.h"

#include <string.h>

/** @brief Initialise standalone state (SLAVE, no program). */
void irr_standalone_init(irr_standalone_t *s)
{
    memset(s, 0, sizeof(*s));
    s->mode = IRR_MODE_SLAVE;
    s->program.valid = false;
    s->program.enabled = false;
    s->delivery_active = false;
}

/** @brief Check structure only; caller-supplied authority flags are ignored. */
bool irr_standalone_program_valid(const irr_standalone_program_t *p)
{
    if (p == NULL || p->count > IRR_STANDALONE_MAX_PROGRAMS) {
        return false;
    }
    for (uint8_t i = 0; i < p->count; i++) {
        if (!irr_recurrence_valid(&p->entry[i].schedule) ||
            p->entry[i].dose_ul == 0 ||
            p->entry[i].dose_ul == IRR_OPERATION_VOLUME_UNKNOWN) {
            return false;
        }
    }
    return true;
}

/**
 * @brief Compare two programs entry-by-entry for read-back verification.
 * @param a  First program.
 * @param b  Second program.
 * @return   true when both programs are identical.
 */
static bool program_equal(const irr_standalone_program_t *a,
                          const irr_standalone_program_t *b)
{
    if (a->count != b->count) {
        return false;
    }
    for (uint8_t i = 0; i < a->count; i++) {
        const irr_recurrence_t *ra = &a->entry[i].schedule;
        const irr_recurrence_t *rb = &b->entry[i].schedule;
        /* Legacy zero means one start, as in the scheduler. */
        const uint8_t starts_a = ra->start_count ? ra->start_count : 1;
        const uint8_t starts_b = rb->start_count ? rb->start_count : 1;
        if (ra->kind != rb->kind || ra->weekday_mask != rb->weekday_mask ||
            ra->n_days != rb->n_days ||
            ra->day_of_month != rb->day_of_month ||
            ra->anchor_epoch != rb->anchor_epoch ||
            ra->hour != rb->hour || ra->minute != rb->minute ||
            ra->window_minutes != rb->window_minutes || starts_a != starts_b) {
            return false;
        }
        for (uint8_t start = 1; start < starts_a; start++) {
            if (ra->extra_hour[start - 1] != rb->extra_hour[start - 1] ||
                ra->extra_minute[start - 1] != rb->extra_minute[start - 1]) {
                return false;
            }
        }
        if (a->entry[i].dose_ul != b->entry[i].dose_ul) {
            return false;
        }
    }
    return true;
}

/** @brief Load a program for verification; never enables it. */
bool irr_standalone_load(irr_standalone_t *s, const irr_standalone_program_t *p)
{
    if (s == NULL || s->delivery_active || !irr_standalone_program_valid(p)) {
        return false;
    }
    s->program = *p;
    s->program.valid = false;   /* must be read back and verified */
    s->program.enabled = false; /* never enabled by loading/disconnect */
    return true;
}

/** @brief Verify the loaded program against a read-back copy. */
bool irr_standalone_readback(irr_standalone_t *s,
                             const irr_standalone_program_t *p)
{
    if (s == NULL) {
        return false;
    }
    bool ok = irr_standalone_program_valid(&s->program) &&
              s->program.count != 0 && irr_standalone_program_valid(p) &&
              program_equal(&s->program, p);
    s->program.valid = ok;
    if (!ok) {
        s->program.enabled = false;
    }
    return ok;
}

/** @brief Enable standalone authority only for a verified program. */
bool irr_standalone_enable(irr_standalone_t *s)
{
    if (s == NULL || s->delivery_active) {
        return false;
    }
    if (!s->program.valid || s->program.count == 0 ||
        !irr_standalone_program_valid(&s->program)) {
        s->program.valid = false;
        s->program.enabled = false;
        return false; /* never enable an unverified program */
    }
    s->program.enabled = true;
    return true;
}

/** @brief Disable standalone authority. */
void irr_standalone_disable(irr_standalone_t *s)
{
    s->program.enabled = false;
}

/** @brief Change mode; rejected during delivery or for an unverified AUTO. */
bool irr_standalone_set_mode(irr_standalone_t *s, irr_mode_t mode)
{
    if (s == NULL || s->delivery_active ||
        (mode != IRR_MODE_SLAVE && mode != IRR_MODE_AUTO && mode != IRR_MODE_TEST)) {
        return false; /* stop before ownership change (SC56) */
    }
    if (mode == IRR_MODE_AUTO &&
        !(s->program.valid && s->program.enabled && s->program.count != 0 &&
          irr_standalone_program_valid(&s->program))) {
        return false; /* AUTO requires a verified, explicitly enabled program */
    }
    s->mode = mode;
    return true;
}

/** @brief Mark a delivery as started (fences ownership changes). */
void irr_standalone_delivery_started(irr_standalone_t *s)
{
    s->delivery_active = true;
}

/** @brief Mark a delivery as stopped. */
void irr_standalone_delivery_stopped(irr_standalone_t *s)
{
    s->delivery_active = false;
}

/* Target self-check: load, verify and enable a minimal program. */
/** @brief Target self-check: load, verify and enable a minimal program. */
int irr_standalone_selfcheck(void)
{
    irr_standalone_t s;
    irr_standalone_init(&s);

    irr_standalone_program_t p;
    memset(&p, 0, sizeof(p));
    p.count = 1;
    p.entry[0].schedule.kind = IRR_RECUR_DAILY;
    p.entry[0].schedule.hour = 6;
    p.entry[0].schedule.minute = 0;
    p.entry[0].schedule.window_minutes = 30;
    p.entry[0].dose_ul = 5000;

    if (!irr_standalone_load(&s, &p)) {
        return 1;
    }
    if (!irr_standalone_readback(&s, &p)) {
        return 1;
    }
    return irr_standalone_enable(&s) ? 0 : 1;
}
