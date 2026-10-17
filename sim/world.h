#ifndef SIM_WORLD_H
#define SIM_WORLD_H

/*
 * Simplified physical model (host only): water tank, pumps, valves, pressure,
 * flow, soil moisture, environment (temperature/light/humidity) and battery.
 *
 * The model reads actuator states via the HAL output API (set by firmware) and
 * publishes sensor values read back through the HAL ADC API. It advances in
 * accelerated simulation time so multi-day scenarios run quickly.
 */

#include <stdint.h>

#include "../hal/hal.h"

#ifdef __cplusplus
extern "C" {
#endif

#define WORLD_MAX_VC 32

typedef struct world {
    /* hydraulic */
    float tank_capacity_l;
    float tank_volume_l;
    float pump_flow_l_min;         /* nominal pump flow */
    float pump_pressure_kpa;       /* nominal pump head */
    float pressure_kpa;            /* current main pressure (derived) */
    float flow_ml_min;             /* current flow (derived) */
    int   tank_empty;

    /* soil (per VC) */
    float soil_moist_pct[WORLD_MAX_VC];   /* 0..100 */
    float soil_field_capacity_pct;        /* saturated value */

    /* environment */
    float ambient_temp_c;
    float light_lux;
    float humidity_pct;
    float day_hours;               /* current time of day 0..24 (accelerated) */

    /* battery */
    float batt_soc_pct;
    float batt_voltage_mv;

    /* sim clock */
    uint32_t sim_time_ms;
    uint32_t scale_percent;        /* 100 = real time */

    /* fault flags (also see fault.h) */
    uint32_t leak_permille;        /* hydraulic leak severity 0..1000 */
    uint32_t clog_permille;        /* hydraulic clog severity 0..1000 */
} world_t;

void world_init(world_t *w);

/* Advance the model by sim-dt milliseconds. */
void world_step(world_t *w, uint32_t dt_ms);

/* Read a sensor channel (used by hal_host). */
int16_t world_adc_read(world_t *w, hal_adc_channel_t ch);

/* Per-VC soil moisture (used by hal_host indexed ADC read). */
int16_t world_vc_soil_read(world_t *w, uint8_t index);

/* Convenience: run the world at `scale`% of real time in a loop (world thread). */
void world_run(world_t *w);

#ifdef __cplusplus
}
#endif

#endif /* SIM_WORLD_H */
