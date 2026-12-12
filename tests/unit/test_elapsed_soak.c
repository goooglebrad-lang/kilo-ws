#include "shared/control/moisture.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>

static irr_moisture_config_t config(void)
{
    irr_moisture_config_t c = {0};
    c.dose_ul = 10; c.daily_cap_ul = 100; c.campaign_cap_ul = 100;
    c.dry_threshold_permille = 300; c.wet_threshold_permille = 600;
    c.soak_minutes = 1; c.max_sample_age_us = INT64_C(120000000);
    c.max_campaign_doses = 10; c.campaign_max_elapsed_s = 60;
    return c;
}

static irr_moisture_outputs_t evaluate(irr_moisture_t *m, int64_t now,
                                      int64_t sample, int value)
{
    irr_moisture_inputs_t i = {0};
    i.now_us = now; i.window_open = true;
    i.moisture.timestamp_us = sample; i.moisture.quality = IRR_QUALITY_VALID;
    i.moisture.value = value;
    irr_moisture_outputs_t o;
    irr_moisture_update_civil(m, &i, 1000, true, &o);
    return o;
}

int main(void)
{
    const int64_t sec = INT64_C(1000000);
    irr_moisture_config_t c = config(), changed = c;
    irr_moisture_t m;
    irr_moisture_init(&m, &c);
    assert(irr_moisture_record_dose_civil(&m, 10, 0, 1000, true));
    assert(irr_moisture_hold(&m, 30 * sec));
    irr_moisture_outputs_t o = evaluate(&m, 60 * sec, 60 * sec, 100);
    assert(o.state == IRR_MOISTURE_AWAITING_SOAK && !o.dose_now);
    assert(o.limit_reason == IRR_MOISTURE_LIMIT_ELAPSED);
    assert(!irr_moisture_rearm(&m, 60 * sec));
    changed.campaign_max_elapsed_s = 0;
    assert(!irr_moisture_reconfigure(&m, &changed, 60 * sec));
    o = evaluate(&m, 90 * sec, 89 * sec, 100);
    assert(o.state == IRR_MOISTURE_AWAITING_SOAK && !o.dose_now);
    o = evaluate(&m, 90 * sec, 90 * sec, 700);
    assert(o.state == IRR_MOISTURE_TARGET_REACHED && !o.dose_now);
    assert(irr_moisture_rearm(&m, 90 * sec));

    irr_moisture_recovery_t r = {0};
    r.reserved_ul = 10; r.doses_reserved = 1;
    r.campaign_ul = 10; r.campaign_doses = 1;
    r.state = IRR_MOISTURE_LIMIT_REACHED;
    r.soak_duration_us = 60 * sec;
    irr_moisture_init(&m, &c);
    assert(irr_moisture_restore(&m, &r, 0));
    assert(m.state == IRR_MOISTURE_AWAITING_SOAK);
    assert(!irr_moisture_rearm(&m, 0));
    o = evaluate(&m, 60 * sec, 59 * sec, 100);
    assert(o.state == IRR_MOISTURE_AWAITING_SOAK && !o.dose_now);
    o = evaluate(&m, 60 * sec, 60 * sec, 100);
    assert(o.state == IRR_MOISTURE_LIMIT_REACHED && !o.dose_now);
    assert(irr_moisture_rearm(&m, 60 * sec));

    r.state = IRR_MOISTURE_AWAITING_SOAK;
    irr_moisture_init(&m, &c);
    assert(irr_moisture_restore(&m, &r, 0));
    o = evaluate(&m, 0, 0, 100);
    assert(o.state == IRR_MOISTURE_AWAITING_SOAK && !o.dose_now);
    assert(!irr_moisture_reconfigure(&m, &changed, 0));
    assert(!irr_moisture_rearm(&m, 0));
    o = evaluate(&m, 60 * sec, 60 * sec, 100);
    assert(o.state == IRR_MOISTURE_LIMIT_REACHED && !o.dose_now);
    return 0;
}
