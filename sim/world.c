#include "world.h"

#include <math.h>
#include <string.h>

#include "../hal/hal.h"
#include "../shared/os/os.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

void world_init(world_t *w)
{
    memset(w, 0, sizeof(*w));
    w->tank_capacity_l = 50.0f;
    w->tank_volume_l = 50.0f;
    w->pump_flow_l_min = 0.75f;
    w->pump_pressure_kpa = 300.0f;
    w->soil_field_capacity_pct = 60.0f;
    for (int i = 0; i < WORLD_MAX_VC; i++)
        w->soil_moist_pct[i] = 30.0f;
    w->ambient_temp_c = 22.0f;
    w->light_lux = 0.0f;
    w->humidity_pct = 45.0f;
    w->day_hours = 8.0f;
    w->batt_soc_pct = 100.0f;
    w->batt_voltage_mv = 4200.0f;
    w->scale_percent = 100;
}

static int pump_on(world_t *w)
{
    return hal_output_get(HAL_OUT_PC_PUMP1) > 500 ||
           hal_output_get(HAL_OUT_PC_PUMP2) > 500;
}

static int any_pc_valve_open(world_t *w)
{
    return hal_output_get(HAL_OUT_PC_VALVE1) > 500 ||
           hal_output_get(HAL_OUT_PC_VALVE2) > 500 ||
           hal_output_get(HAL_OUT_PC_VALVE3) > 500 ||
           hal_output_get(HAL_OUT_PC_VALVE4) > 500;
}

static int any_vc_valve_open(world_t *w)
{
    for (int i = 0; i < WORLD_MAX_VC; i++)
        if (hal_output_get_indexed(HAL_OUT_VC_VALVE, (uint8_t)i) > 500)
            return 1;
    return 0;
}

void world_step(world_t *w, uint32_t dt_ms)
{
    float dt_s = (float)dt_ms / 1000.0f;
    w->sim_time_ms += dt_ms;

    /* advance time of day (accelerated) */
    w->day_hours += dt_s * ((float)w->scale_percent / 100.0f) * (24.0f / 86400.0f);
    if (w->day_hours >= 24.0f)
        w->day_hours -= 24.0f;

    /* environment: daylight and temperature follow the day cycle */
    float phase = (w->day_hours - 6.0f) / 12.0f;      /* 0..2, 0 at 06:00 */
    float daylight = (phase >= 0.0f && phase <= 1.0f) ? sinf(phase * (float)M_PI) : 0.0f;
    w->light_lux = daylight * 25000.0f;
    float temp = w->ambient_temp_c + 6.0f * daylight;

    int pump = pump_on(w);
    int pc_open = any_pc_valve_open(w);
    int vc_open = any_vc_valve_open(w);
    int any_open = pc_open || vc_open;

    /* hydraulic */
    float leak = (float)w->leak_permille / 1000.0f;
    float clog = (float)w->clog_permille / 1000.0f;

    if (pump) {
        if (any_open && w->tank_volume_l > 0.0f) {
            w->pressure_kpa = w->pump_pressure_kpa * (0.6f + 0.4f * (1.0f - clog));
            w->flow_ml_min = w->pump_flow_l_min * 1000.0f * (1.0f - leak) * (1.0f - 0.7f * clog);
        } else {
            w->pressure_kpa = w->pump_pressure_kpa;
            w->flow_ml_min = 0.0f;
        }
    } else {
        w->pressure_kpa *= 0.9f;                      /* decay */
        w->flow_ml_min = 0.0f;
    }

    /* tank drain */
    if (w->flow_ml_min > 0.0f) {
        float drain_l = w->flow_ml_min * dt_s / 60000.0f;
        w->tank_volume_l -= drain_l;
        if (w->tank_volume_l < 0.0f) {
            w->tank_volume_l = 0.0f;
            w->tank_empty = 1;
        }
    }

    /* soil: add water from open VC valves (equal split) + evapotranspiration */
    int open_vc_count = 0;
    for (int i = 0; i < WORLD_MAX_VC; i++)
        if (hal_output_get_indexed(HAL_OUT_VC_VALVE, (uint8_t)i) > 500)
            open_vc_count++;

    for (int i = 0; i < WORLD_MAX_VC; i++) {
        float moist = w->soil_moist_pct[i];
        if (hal_output_get_indexed(HAL_OUT_VC_VALVE, (uint8_t)i) > 500 && open_vc_count > 0) {
            float add_ml = (w->flow_ml_min / (float)open_vc_count) * dt_s / 60.0f;
            moist += add_ml * 0.6f;                   /* % gain per ml */
        }
        /* evapotranspiration: faster when warm and bright */
        float evap = 0.05f * dt_s * (1.0f + 0.02f * (temp - 20.0f) + 0.0005f * w->light_lux);
        moist -= evap;
        if (moist < 0.0f) moist = 0.0f;
        if (moist > 100.0f) moist = 100.0f;
        w->soil_moist_pct[i] = moist;
    }

    /* battery */
    w->batt_soc_pct -= 0.001f * dt_s;                 /* slow self-discharge */
    if (w->batt_soc_pct < 0.0f) w->batt_soc_pct = 0.0f;
    w->batt_voltage_mv = 3300.0f + 900.0f * (w->batt_soc_pct / 100.0f);

    (void)temp;
}

int16_t world_adc_read(world_t *w, hal_adc_channel_t ch)
{
    switch (ch) {
    case HAL_ADC_PC_PRESSURE1: return (int16_t)w->pressure_kpa;
    case HAL_ADC_PC_PRESSURE2: return (int16_t)(w->pressure_kpa * 0.99f);
    case HAL_ADC_PC_FLOW_RATE: return (int16_t)w->flow_ml_min;
    case HAL_ADC_PC_TANK_LEVEL: return (int16_t)(w->tank_volume_l / w->tank_capacity_l * 100.0f);
    case HAL_ADC_PC_WET:       return 0;
    case HAL_ADC_PC_UMOT:      return 12000;
    case HAL_ADC_VC_SOIL_MOIST: {
        /* returns soil moisture of the "active" VC; indexed reads use world_adc_vc */
        return 0;
    }
    case HAL_ADC_VC_LIGHT:     return (int16_t)w->light_lux;
    case HAL_ADC_VC_VALVE_V:   return 12000;
    case HAL_ADC_VC_TEMP:      return (int16_t)(w->ambient_temp_c * 10.0f);
    case HAL_ADC_WC_BATT_V:    return (int16_t)w->batt_voltage_mv;
    case HAL_ADC_WC_TEMP:      return (int16_t)(w->ambient_temp_c * 10.0f);
    case HAL_ADC_WC_HUMID:     return (int16_t)w->humidity_pct;
    default:                   return 0;
    }
}

/* Per-VC soil moisture read (indexed). */
int16_t world_vc_soil_read(world_t *w, uint8_t index)
{
    if (index >= WORLD_MAX_VC)
        return 0;
    return (int16_t)(w->soil_moist_pct[index] * 10.0f);
}

void world_run(world_t *w)
{
    const uint32_t period_ms = 100;   /* real-time tick */
    uint32_t prev = os_tick_ms();
    for (;;) {
        os_task_delay_until(&prev, period_ms);
        uint32_t scale = w->scale_percent ? w->scale_percent : 100;
        uint32_t dt = period_ms * scale / 100;
        world_step(w, dt);
    }
}
