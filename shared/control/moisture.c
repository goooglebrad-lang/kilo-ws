#include "shared/control/moisture.h"

#include <string.h>

static uint64_t u64_sat_add(uint64_t a, uint64_t b)
{
    if (UINT64_MAX - a < b) {
        return UINT64_MAX;
    }
    return a + b;
}

static bool moisture_valid(const irr_telemetry_t *t)
{
    return t->quality == IRR_QUALITY_VALID;
}

void irr_moisture_init(irr_moisture_t *m, const irr_moisture_config_t *cfg)
{
    memset(m, 0, sizeof(*m));
    if (cfg != NULL) {
        m->cfg = *cfg;
    }
    m->state = IRR_MOISTURE_IDLE;
    m->reserved_today_ul = 0;
    m->reserved_day_index = 0;
    m->soak_started_epoch = 0;
    m->last_dose_epoch = 0;
    m->doses_today = 0;
}

void irr_moisture_restore(irr_moisture_t *m, uint64_t reserved_today_ul,
                          int32_t day_index, irr_moisture_state_t state,
                          int64_t soak_started_epoch, uint32_t doses_today)
{
    m->reserved_today_ul = reserved_today_ul;
    m->reserved_day_index = day_index;
    m->state = state;
    m->soak_started_epoch = soak_started_epoch;
    m->doses_today = doses_today;
}

void irr_moisture_update(irr_moisture_t *m, const irr_moisture_inputs_t *in,
                         irr_moisture_outputs_t *out)
{
    out->state = m->state;
    out->dose_now = false;
    out->dose_ul = 0;

    /* Rolling day rollover resets the reservation. */
    if (in->day_index != m->reserved_day_index) {
        m->reserved_today_ul = 0;
        m->doses_today = 0;
        m->reserved_day_index = in->day_index;
        m->state = IRR_MOISTURE_IDLE;
    }

    /* Post-soak re-evaluation. */
    if (m->state == IRR_MOISTURE_AWAITING_SOAK) {
        int64_t soak_seconds = (int64_t)m->cfg.soak_minutes * 60;
        if (in->now_epoch - m->soak_started_epoch >= soak_seconds) {
            if (moisture_valid(&in->moisture) &&
                in->moisture.value >= m->cfg.wet_threshold_permille) {
                m->state = IRR_MOISTURE_TARGET_REACHED;
            } else {
                m->state = IRR_MOISTURE_IDLE;
            }
        }
    }

    out->state = m->state;

    if (m->state == IRR_MOISTURE_TARGET_REACHED) {
        return; /* campaign terminated */
    }
    if (!moisture_valid(&in->moisture)) {
        return; /* stale/invalid sensor inhibits the mode */
    }
    if (m->state == IRR_MOISTURE_AWAITING_SOAK) {
        return; /* no premature repeated dose (SC66) */
    }

    if (in->window_open && in->moisture.value < m->cfg.dry_threshold_permille) {
        uint64_t remaining = 0;
        if (m->cfg.daily_cap_ul > m->reserved_today_ul) {
            remaining = m->cfg.daily_cap_ul - m->reserved_today_ul;
        }
        if (remaining > 0) {
            out->dose_now = true;
            out->dose_ul = (m->cfg.dose_ul < remaining) ? m->cfg.dose_ul
                                                        : remaining;
        }
    }
}

void irr_moisture_record_dose(irr_moisture_t *m, uint64_t dose_ul,
                              int64_t now_epoch)
{
    m->reserved_today_ul = u64_sat_add(m->reserved_today_ul, dose_ul);
    m->doses_today++;
    m->last_dose_epoch = now_epoch;
    m->state = IRR_MOISTURE_AWAITING_SOAK;
    m->soak_started_epoch = now_epoch;
}

void irr_moisture_reach_target(irr_moisture_t *m)
{
    m->state = IRR_MOISTURE_TARGET_REACHED;
}

/* Target self-check: dry sensor inside the window releases one dose. */
int irr_moisture_selfcheck(void)
{
    irr_moisture_config_t c;
    c.dose_ul = 5000;
    c.daily_cap_ul = 15000;
    c.dry_threshold_permille = 300;
    c.wet_threshold_permille = 600;
    c.soak_minutes = 30;

    irr_moisture_t m;
    irr_moisture_init(&m, &c);

    irr_moisture_inputs_t in;
    in.moisture.value = 100;
    in.moisture.scale = 0;
    in.moisture.quality = IRR_QUALITY_VALID;
    in.moisture.timestamp_us = 0;
    in.now_epoch = 0;
    in.day_index = 0;
    in.window_open = true;

    irr_moisture_outputs_t out;
    irr_moisture_update(&m, &in, &out);
    return out.dose_now ? 0 : 1;
}
