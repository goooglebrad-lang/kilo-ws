/**
 * @file moisture.c
 * @brief Implementation of the bounded moisture campaign (see moisture.h).
 *
 * @req WC-T-001
 * @req WC-T-002
 */

#include "shared/control/moisture.h"

#include <string.h>

/** @brief Validate every configuration field and their relationships. */
bool irr_moisture_config_valid(const irr_moisture_config_t *cfg)
{
    return cfg != NULL && cfg->dose_ul > 0u && cfg->daily_cap_ul != UINT64_MAX &&
        cfg->dose_ul <= cfg->daily_cap_ul && cfg->dry_threshold_permille >= 0 &&
        cfg->dry_threshold_permille < cfg->wet_threshold_permille &&
        cfg->wet_threshold_permille <= 1000 && cfg->max_sample_age_us > 0 &&
        cfg->max_sample_age_us < IRR_TIME_NEVER && cfg->sensor_warmup_us >= 0 &&
        cfg->sensor_warmup_us < IRR_TIME_NEVER && cfg->campaign_cap_ul != UINT64_MAX &&
        cfg->campaign_cap_ul >= cfg->dose_ul && cfg->max_campaign_doses > 0u &&
        cfg->max_campaign_doses != UINT32_MAX;
}

/**
 * @brief Test whether a moisture sample is fresh, valid and past warm-up.
 * @param m      Campaign context.
 * @param t      Telemetry sample.
 * @param now_us Current monotonic instant.
 * @return       true when the sample may drive a decision.
 */
static bool moisture_valid(const irr_moisture_t *m, const irr_telemetry_t *t, irr_time_us now_us)
{
    return t->quality == IRR_QUALITY_VALID && t->scale == 0 &&
        t->value >= 0 && t->value <= 1000 && t->timestamp_us >= 0 &&
        t->timestamp_us <= now_us && now_us - t->timestamp_us <= m->cfg.max_sample_age_us &&
        (m->warmup_duration_us == 0 ||
         (t->timestamp_us >= m->warmup_started_us &&
          t->timestamp_us - m->warmup_started_us >= m->warmup_duration_us));
}

/**
 * @brief Test whether the supplied instant is valid and monotonic.
 * @param m      Campaign context.
 * @param now_us Instant to check.
 * @return       true when the instant may be used.
 */
static bool time_valid(const irr_moisture_t *m, irr_time_us now_us)
{
    return now_us >= 0 && now_us != IRR_TIME_NEVER && now_us >= m->last_now_us;
}

/** @brief Initialise a campaign; an invalid configuration starts inhibited. */
void irr_moisture_init(irr_moisture_t *m, const irr_moisture_config_t *cfg)
{
    if (m == NULL) return;
    memset(m, 0, sizeof(*m));
    if (cfg != NULL) {
        m->cfg = *cfg;
    }
    m->state = irr_moisture_config_valid(cfg) ? IRR_MOISTURE_IDLE : IRR_MOISTURE_INHIBITED;
    m->warmup_duration_us = m->cfg.sensor_warmup_us;
    m->recovery_open = true;
}

/** @brief Restore validated aggregate evidence on a freshly initialised context. */
bool irr_moisture_restore(irr_moisture_t *m, const irr_moisture_recovery_t *e,
                          irr_time_us now_us)
{
    if (m == NULL) return false;
    if (!time_valid(m, now_us)) return false;
    if (!m->recovery_open) return false;
    m->recovery_open = false;
    if (e == NULL) {
        m->state = IRR_MOISTURE_INHIBITED;
        return false;
    }
    uint64_t reserved_ul = e->reserved_ul, campaign_ul = e->campaign_ul;
    uint32_t doses_reserved = e->doses_reserved, campaign_doses = e->campaign_doses;
    irr_moisture_state_t state = e->state;
    if (!irr_moisture_config_valid(&m->cfg) || reserved_ul == UINT64_MAX ||
        campaign_ul == UINT64_MAX || doses_reserved == UINT32_MAX ||
        campaign_doses == UINT32_MAX || (unsigned)state > (unsigned)IRR_MOISTURE_LIMIT_REACHED ||
        reserved_ul < doses_reserved ||
        campaign_ul < campaign_doses || e->soak_duration_us < 0 ||
        e->soak_duration_us == IRR_TIME_NEVER || e->warmup_duration_us < 0 ||
        e->warmup_duration_us == IRR_TIME_NEVER ||
        ((reserved_ul == 0u) != (doses_reserved == 0u)) ||
        ((campaign_ul == 0u) != (campaign_doses == 0u)) ||
        (state == IRR_MOISTURE_AWAITING_SOAK && campaign_ul == 0u)) {
        m->state = IRR_MOISTURE_INHIBITED;
        return false;
    }
    m->reserved_ul = reserved_ul;
    m->state = state;
    m->soak_started_us = now_us;
    m->last_dose_us = now_us;
    m->last_now_us = now_us;
    m->doses_reserved = doses_reserved;
    m->campaign_ul = campaign_ul;
    m->campaign_doses = campaign_doses;
    m->warmup_started = true;
    m->warmup_started_us = now_us;
    m->soak_duration_us = (irr_time_us)m->cfg.soak_minutes * INT64_C(60000000);
    if (e->soak_duration_us > m->soak_duration_us) m->soak_duration_us = e->soak_duration_us;
    m->warmup_duration_us = m->cfg.sensor_warmup_us;
    if (e->warmup_duration_us > m->warmup_duration_us) m->warmup_duration_us = e->warmup_duration_us;
    m->limit_pending = e->limit_pending || campaign_ul >= m->cfg.campaign_cap_ul ||
                       campaign_doses >= m->cfg.max_campaign_doses;
    return true;
}

/** @brief Apply a new configuration, preserving longer pending timing bounds. */
bool irr_moisture_reconfigure(irr_moisture_t *m, const irr_moisture_config_t *cfg,
                              irr_time_us now_us)
{
    if (m == NULL || !irr_moisture_config_valid(cfg) || !time_valid(m, now_us)) return false;
    irr_time_us soak = (irr_time_us)cfg->soak_minutes * INT64_C(60000000);
    if (m->state == IRR_MOISTURE_AWAITING_SOAK && soak > m->soak_duration_us)
        m->soak_duration_us = soak;
    if (cfg->sensor_warmup_us > m->warmup_duration_us)
        m->warmup_duration_us = cfg->sensor_warmup_us;
    if (m->campaign_ul >= cfg->campaign_cap_ul || m->campaign_doses >= cfg->max_campaign_doses)
        m->limit_pending = true;
    m->cfg = *cfg;
    m->last_now_us = now_us;
    m->recovery_open = false;
    return true;
}

/** @brief Re-arm the campaign after target/limit termination. */
bool irr_moisture_rearm(irr_moisture_t *m, irr_time_us now_us)
{
    if (m == NULL || !irr_moisture_config_valid(&m->cfg) || !time_valid(m, now_us) ||
        (m->state != IRR_MOISTURE_TARGET_REACHED && m->state != IRR_MOISTURE_LIMIT_REACHED))
        return false;
    m->campaign_ul = 0u;
    m->campaign_doses = 0u;
    m->limit_pending = false;
    m->state = IRR_MOISTURE_IDLE;
    m->last_now_us = now_us;
    m->recovery_open = false;
    return true;
}

/** @brief Evaluate the campaign and decide whether a bounded dose is due. */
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
    m->recovery_open = false;
    if (!m->warmup_started) {
        m->warmup_started = true;
        m->warmup_started_us = in->now_us;
    }

    /* All charges are no younger than the most recent dose. Waiting a full
     * 24h from that dose can over-retain water, but cannot expire any early. */
    if (m->doses_reserved != 0u &&
        in->now_us - m->last_dose_us >= INT64_C(86400000000)) {
        m->reserved_ul = 0u;
        m->doses_reserved = 0u;
    }

    /* Post-soak re-evaluation. */
    if (m->state == IRR_MOISTURE_AWAITING_SOAK) {
        if (in->now_us - m->soak_started_us >= m->soak_duration_us &&
            moisture_valid(m, &in->moisture, in->now_us) &&
            in->moisture.timestamp_us >= m->soak_started_us &&
            in->moisture.timestamp_us - m->soak_started_us >= m->soak_duration_us) {
            if (m->limit_pending || m->campaign_ul >= m->cfg.campaign_cap_ul ||
                m->campaign_doses >= m->cfg.max_campaign_doses) {
                m->state = IRR_MOISTURE_LIMIT_REACHED;
            } else if (in->moisture.value >= m->cfg.wet_threshold_permille) {
                m->state = IRR_MOISTURE_TARGET_REACHED;
            } else {
                m->state = IRR_MOISTURE_IDLE;
            }
        }
    }

    if (m->state == IRR_MOISTURE_IDLE &&
        (m->limit_pending || m->campaign_ul >= m->cfg.campaign_cap_ul ||
         m->campaign_doses >= m->cfg.max_campaign_doses))
        m->state = IRR_MOISTURE_LIMIT_REACHED;
    if (m->state == IRR_MOISTURE_IDLE && moisture_valid(m, &in->moisture, in->now_us) &&
        in->moisture.value >= m->cfg.wet_threshold_permille)
        m->state = IRR_MOISTURE_TARGET_REACHED;

    out->state = m->state;

    if (m->state == IRR_MOISTURE_TARGET_REACHED || m->state == IRR_MOISTURE_LIMIT_REACHED) {
        return; /* campaign terminated */
    }
    if (!moisture_valid(m, &in->moisture, in->now_us) || m->doses_reserved == UINT32_MAX) {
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
        uint64_t campaign_remaining = m->cfg.campaign_cap_ul - m->campaign_ul;
        if (remaining > campaign_remaining) remaining = campaign_remaining;
        if (remaining > 0) {
            out->dose_now = true;
            out->dose_ul = (m->cfg.dose_ul < remaining) ? m->cfg.dose_ul
                                                        : remaining;
        }
    }
}

/** @brief Record a released dose and enter the post-soak wait. */
bool irr_moisture_record_dose(irr_moisture_t *m, uint64_t dose_ul,
                              irr_time_us now_us)
{
    if (m == NULL || !irr_moisture_config_valid(&m->cfg) || !time_valid(m, now_us) ||
        m->state != IRR_MOISTURE_IDLE || dose_ul == 0u || dose_ul > m->cfg.dose_ul ||
        m->reserved_ul > m->cfg.daily_cap_ul || m->doses_reserved == UINT32_MAX ||
        m->limit_pending || m->campaign_ul >= m->cfg.campaign_cap_ul ||
        m->campaign_doses >= m->cfg.max_campaign_doses ||
        dose_ul > m->cfg.campaign_cap_ul - m->campaign_ul ||
        dose_ul > m->cfg.daily_cap_ul - m->reserved_ul) return false;
    m->reserved_ul += dose_ul;
    m->doses_reserved++;
    m->campaign_ul += dose_ul;
    m->campaign_doses++;
    m->limit_pending = m->campaign_ul >= m->cfg.campaign_cap_ul ||
                       m->campaign_doses >= m->cfg.max_campaign_doses;
    m->last_dose_us = now_us;
    m->last_now_us = now_us;
    m->state = IRR_MOISTURE_AWAITING_SOAK;
    m->recovery_open = false;
    m->soak_started_us = now_us;
    m->soak_duration_us = (irr_time_us)m->cfg.soak_minutes * INT64_C(60000000);
    return true;
}

/** @brief Defer soak and bucket aging while admitted work is live. */
bool irr_moisture_hold(irr_moisture_t *m, irr_time_us now_us)
{
    if (m == NULL || m->state != IRR_MOISTURE_AWAITING_SOAK || !time_valid(m, now_us))
        return false;
    m->last_now_us = now_us;
    m->last_dose_us = now_us;
    m->soak_started_us = now_us;
    m->recovery_open = false;
    return true;
}

/** @brief Explicitly terminate an idle campaign as target reached. */
void irr_moisture_reach_target(irr_moisture_t *m)
{
    if (m != NULL && m->state == IRR_MOISTURE_IDLE) {
        m->state = IRR_MOISTURE_TARGET_REACHED;
        m->recovery_open = false;
    }
}

/* Target self-check: dry sensor inside the window releases one dose. */
/** @brief Target self-check: a dry sensor inside the window releases one dose. */
int irr_moisture_selfcheck(void)
{
    irr_moisture_config_t c;
    c.dose_ul = 5000;
    c.daily_cap_ul = 15000;
    c.dry_threshold_permille = 300;
    c.wet_threshold_permille = 600;
    c.soak_minutes = 30;
    c.max_sample_age_us = 1;
    c.sensor_warmup_us = 0;
    c.campaign_cap_ul = 15000;
    c.max_campaign_doses = 3;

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
