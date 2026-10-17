#ifndef HAL_H
#define HAL_H

/*
 * Hardware Abstraction Layer - interface contract.
 *
 * The firmware (shared libs, controllers) accesses ALL hardware through this
 * interface. On the host it is backed by the simulation (hal/hal_host.c); on
 * the target it is backed by real peripherals (hal/hal_target.c). The API is
 * functional and board-agnostic: channels/outputs are enumerated by meaning,
 * not by MCU pin, so the same firmware compiles for both backends.
 */

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Non-volatile storage (SPI NOR / SD / FRAM) -------------------------- */

typedef enum {
    HAL_FLASH_NOR  = 0,   /* WC: W25Q16 (config, logs) */
    HAL_FLASH_SD   = 1,   /* WC: SD 16GB (ring history, debug logs) */
    HAL_FLASH_FRAM = 2,   /* PC: 1 Mbit FRAM (config, statistics, faults) */
} hal_flash_kind_t;

typedef struct hal_flash *hal_flash_t;

hal_flash_t hal_flash_open(hal_flash_kind_t kind, const char *name, uint32_t size);
void        hal_flash_close(hal_flash_t f);
int         hal_flash_read(hal_flash_t f, uint32_t addr, void *buf, uint32_t len);
int         hal_flash_write(hal_flash_t f, uint32_t addr, const void *buf, uint32_t len);
int         hal_flash_erase(hal_flash_t f, uint32_t addr, uint32_t len);
uint32_t    hal_flash_size(hal_flash_t f);

/* ---- RS-485 / UART port -------------------------------------------------- */

typedef struct hal_uart *hal_uart_t;
typedef void (*hal_uart_rx_cb_t)(void *ctx, const uint8_t *data, uint32_t len);

/* Open the shared RS-485 bus as `node_addr`. */
hal_uart_t hal_uart_open(uint8_t node_addr);
void       hal_uart_set_rx_cb(hal_uart_t u, hal_uart_rx_cb_t cb, void *ctx);
int        hal_uart_write(hal_uart_t u, const uint8_t *data, uint32_t len);
uint8_t    hal_uart_addr(hal_uart_t u);
void       hal_uart_close(hal_uart_t u);

/* ---- Analog inputs (sensors) --------------------------------------------- */

typedef enum {
    HAL_ADC_PC_PRESSURE1 = 0,  /* kPa */
    HAL_ADC_PC_PRESSURE2,      /* kPa */
    HAL_ADC_PC_FLOW_RATE,      /* ml/min */
    HAL_ADC_PC_TANK_LEVEL,     /* % */
    HAL_ADC_PC_WET,            /* leak sensor 0/1 */
    HAL_ADC_PC_UMOT,           /* mV */
    HAL_ADC_VC_SOIL_MOIST,     /* % * 10 */
    HAL_ADC_VC_LIGHT,          /* lux */
    HAL_ADC_VC_VALVE_V,        /* mV */
    HAL_ADC_VC_TEMP,           /* degC * 10 */
    HAL_ADC_WC_BATT_V,         /* mV */
    HAL_ADC_WC_TEMP,           /* degC * 10 */
    HAL_ADC_WC_HUMID,          /* % */
    HAL_ADC_COUNT
} hal_adc_channel_t;

int16_t hal_adc_read(hal_adc_channel_t ch);

/* Indexed read for per-instance channels (e.g. VC soil moisture by VC index). */
int16_t hal_adc_read_indexed(hal_adc_channel_t ch, uint8_t index);

/* ---- Digital / PWM outputs (actuators) ----------------------------------- */

typedef enum {
    HAL_OUT_PC_PUMP1 = 0,
    HAL_OUT_PC_PUMP2,
    HAL_OUT_PC_VALVE1,
    HAL_OUT_PC_VALVE2,
    HAL_OUT_PC_VALVE3,
    HAL_OUT_PC_VALVE4,
    HAL_OUT_VC_VALVE,          /* VC index is encoded separately by VC firmware */
    HAL_OUT_PC_LED_RED,
    HAL_OUT_PC_LED_GREEN,
    HAL_OUT_VC_LED,
    HAL_OUT_WC_LED_RDY,
    HAL_OUT_WC_LED_ACC,
    HAL_OUT_WC_PWR1,
    HAL_OUT_WC_PWR2,
    HAL_OUT_COUNT
} hal_output_t;

/*
 * value: 0 = off, 1000 = full. For relays this is on/off; for PWM it is duty.
 * The indexed variants address per-instance actuators (VC valve/LED by VC index
 * 0..31); the plain variants use index 0.
 */
void     hal_output_set(hal_output_t out, uint16_t value);
void     hal_output_set_indexed(hal_output_t out, uint8_t index, uint16_t value);
uint16_t hal_output_get(hal_output_t out);
uint16_t hal_output_get_indexed(hal_output_t out, uint8_t index);

/* ---- Simulation / logical clock ------------------------------------------ */

/* Accelerated simulation time in ms (used for world timestamps). */
uint32_t hal_sim_time_ms(void);
void     hal_sim_scale_set(uint32_t scale_percent);  /* 100 = real time */
uint32_t hal_sim_scale_get(void);

/* ---- Host bootstrap ------------------------------------------------------ */

/* Wires the host HAL to the shared bus and world (host build only). */
struct rs485_bus;
struct world;
void hal_host_init(struct rs485_bus *bus, struct world *world);

#ifdef __cplusplus
}
#endif

#endif /* HAL_H */
