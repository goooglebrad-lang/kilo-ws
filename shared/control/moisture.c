#include "shared/control/moisture.h"

#include <string.h>

bool irr_moisture_config_valid(const irr_moisture_config_t *cfg)
{
    return cfg != NULL && cfg->dose_ul > 0u && cfg->daily_cap_ul != UINT64_MAX &&
        cfg->dose_ul <= cfg->daily_cap_ul && cfg->dry_threshold_permille >= 0 &&
        cfg->dry_threshold_permille < cfg->wet_threshold_permille &&
        cfg->wet_threshold_permille <= 1000;
}

static bool moisture_valid(const irr_telemetry_t *t, irr_time_us now_us)
{
    return t->quality == IRR_QUALITY_VALID && t->scale == 0 &&
        t->value >= 0 && t->value <= 1000 && t->timestamp_us >= 0 &&
        t->timestamp_us <= now_us;
}

static bool time_valid(const irr_moisture_t *m, irr_time_us now_us)
{
    return now_us >= 0 && now_us != IRR_TIME_NEVER && now_us >= m->last_now_us;
}

void irr_moisture_init(irr_moisture_t *m, const irr_moisture_config_t *cfg)
{
    if (m == NULL) return;
    memset(m, 0, sizeof(*m));
    if (cfg != NULL) {
        m->cfg = *cfg;
    }
    m->state = irr_moisture_config_valid(cfg) ? IRR_MOISTURE_IDLE : IRR_MOISTURE_INHIBITED;
}

bool irr_moisture_restore(irr_moisture_t *m, uint64_t reserved_ul,
                          irr_moisture_state_t state, uint32_t doses_reserved,
                          irr_time_us now_us)
{
    if (m == NULL) return false;
    if (!irr_moisture_config_valid(&m->cfg) || reserved_ul == UINT64_MAX ||
        now_us < 0 || now_us == IRR_TIME_NEVER ||
        (unsigned)state > (unsigned)IRR_MOISTURE_TARGET_REACHED ||
        reserved_ul < doses_reserved ||
        ((reserved_ul == 0u) != (doses_reserved == 0u)) ||
        (state == IRR_MOISTURE_AWAITING_SOAK && reserved_ul == 0u)) {
        m->state = IRR_MOISTURE_INHIBITED;
        return false;
    }
    m->reserved_ul = reserved_ul;
    m->state = state;
    m->soak_started_us = now_us;
    m->last_dose_us = now_us;
    m->last_now_us = now_us;
    m->doses_reserved = doses_reserved;
    return true;
}

void irr_moisture_update(irr_moisture_t *m, const irr_moisture_inputs_t *in,
                         irr_moisture_outputs_t *out)
{
    if (out == NULL) return;
    out->state = m == NULL ? IRR_MOISTURE_INHIBITED : m->state;
    out->dose_now = false;
    out->dose_ul = 0;

    if (m == NULL || in == NULL || m->state == IRR_MOISTURE_INHIBITED ||
        !irr_moisture_config_valid(&m->cfg) || !time_valid(m, in->now_us)) return;
    m->last_now_us = in->now_us;

    /* All charges are no younger than the most recent dose. Waiting a full
     * 24h from that dose can over-retain water, but cannot expire any early. */
    if (m->doses_reserved != 0u &&
        in->now_us - m->last_dose_us >= INT64_C(86400000000)) {
        m->reserved_ul = 0u;
        m->doses_reserved = 0u;
    }

    /* Post-soak re-evaluation. */
    if (m->state == IRR_MOISTURE_AWAITING_SOAK) {
        irr_time_us soak_us = (irr_time_us)m->cfg.soak_minutes * INT64_C(60000000);
        if (in->now_us - m->soak_started_us >= soak_us) {
            if (moisture_valid(&in->moisture, in->now_us) &&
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
    if (!moisture_valid(&in->moisture, in->now_us) || m->doses_reserved == UINT32_MAX) {
        return; /* stale/invalid sensor inhibits the mode */
    }
    if (m->state == IRR_MOISTURE_AWAITING_SOAK) {
        return; /* no premature repeated dose (SC66) */
    }

    if (in->window_open && in->moisture.value < m->cfg.dry_threshold_permille) {
        uint64_t remaining = 0;
        if (m->cfg.daily_cap_ul > m->reserved_ul) {
            remaining = m->cfg.daily_cap_ul - m->reserved_ul;
        }
        if (remaining > 0) {
            out->dose_now = true;
            out->dose_ul = (m->cfg.dose_ul < remaining) ? m->cfg.dose_ul
                                                        : remaining;
        }
    }
}

bool irr_moisture_record_dose(irr_moisture_t *m, uint64_t dose_ul,
                              irr_time_us now_us)
{
    if (m == NULL || !irr_moisture_config_valid(&m->cfg) || !time_valid(m, now_us) ||
        m->state != IRR_MOISTURE_IDLE || dose_ul == 0u || dose_ul > m->cfg.dose_ul ||
        m->reserved_ul > m->cfg.daily_cap_ul || m->doses_reserved == UINT32_MAX ||
        dose_ul > m->cfg.daily_cap_ul - m->reserved_ul) return false;
    m->reserved_ul += dose_ul;
    m->doses_reserved++;
    m->last_dose_us = now_us;
    m->last_now_us = now_us;
    m->state = IRR_MOISTURE_AWAITING_SOAK;
    m->soak_started_us = now_us;
    return true;
}

bool irr_moisture_hold(irr_moisture_t *m, irr_time_us now_us)
{
    if (m == NULL || m->state != IRR_MOISTURE_AWAITING_SOAK || !time_valid(m, now_us))
        return false;
    m->last_now_us = now_us;
    m->last_dose_us = now_us;
    m->soak_started_us = now_us;
    return true;
}

void irr_moisture_reach_target(irr_moisture_t *m)
{
    if (m != NULL && m->state != IRR_MOISTURE_INHIBITED)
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
    in.now_us = 0;
    in.window_open = true;

    irr_moisture_outputs_t out;
    irr_moisture_update(&m, &in, &out);
    return out.dose_now ? 0 : 1;
}
