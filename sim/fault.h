#ifndef SIM_FAULT_H
#define SIM_FAULT_H

/*
 * Deterministic fault / error injection (host only).
 *
 * Provides simple, scriptable fault flags that the host HAL and the bus model
 * consult to simulate hardware, hydraulic and communication failures. All
 * injection is grouped here so scenario scripts and tests have one entry point.
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    FAULT_NONE = 0,
    FAULT_ADC_REF_DRIFT,       /* ADC reference drifts -> all ADC reads biased */
    FAULT_SENSOR_OPEN,         /* a sensor reads full-scale (open) */
    FAULT_SENSOR_SHORT,        /* a sensor reads zero (short) */
    FAULT_PUMP1_FAIL,          /* main pump does not build pressure */
    FAULT_PUMP2_FAIL,          /* reserve pump does not build pressure */
    FAULT_VALVE_STUCK_CLOSED,  /* PC valve does not open */
    FAULT_VALVE_STUCK_OPEN,    /* PC valve does not close */
    FAULT_TANK_EMPTY,          /* tank forced empty */
    FAULT_LEAK,                /* hydraulic leak (reduced flow) */
    FAULT_CLOG,                /* hydraulic clog (pressure up, flow down) */
    FAULT_BUS_DROP,            /* RS-485 frames dropped */
    FAULT_BUS_CORRUPT,         /* RS-485 frames corrupted */
    FAULT_COUNT
} fault_id_t;

struct rs485_bus;

void     fault_init(void);
void     fault_attach_bus(struct rs485_bus *b);
void     fault_set(fault_id_t id);
void     fault_clear(fault_id_t id);
void     fault_clear_all(void);
int      fault_active(fault_id_t id);

/* Read the current ADC bias (mV-equivalent) applied when FAULT_ADC_REF_DRIFT. */
int16_t  fault_adc_bias(void);

/* Sensor open/short return values used by hal_host. */
int16_t  fault_sensor_open_value(void);
int16_t  fault_sensor_short_value(void);

#ifdef __cplusplus
}
#endif

#endif /* SIM_FAULT_H */
