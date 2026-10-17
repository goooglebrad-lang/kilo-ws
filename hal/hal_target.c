/*
 * HAL - target MCU backend (skeleton / integration template).
 *
 * NOT part of the host build. When porting to target hardware, implement these
 * functions against the real peripherals and compile this file instead of
 * hal/hal_host.c, together with shared/os/os_freertos.c (FreeRTOS mapping).
 *
 * Channel/output enums in hal.h map to pins as follows (see wc.md / pc.md /
 * vc.md pin tables):
 *
 *   PC  (STM32G030K8):
 *     pressure PRESS1/PRESS2 -> I2C1 (PB8/PB9); flow SINK -> PA15 EXTI counter;
 *     tank LEVEL -> ultrasonic on GPIO; WET -> PA1 ADC; UMOT -> PA2 ADC;
 *     pumps/valves -> TIM1/TIM3 PWM (PA8, PB3, PB6, PA11, PB4, PB5);
 *     LEDs -> PB0 (TIM3_CH3), PC6; FRAM -> I2C1.
 *   VC  (STM32G030F6):
 *     valve -> PA11 PWM; valve sense -> PA0 ADC; soil -> PA7 ADC; light -> PA5 ADC;
 *     temp DS18B20 -> PB3..PB6 UART2 1-Wire; 12V -> PA12 ADC; LED -> PA4 PWM;
 *     RS-485 -> PA2/PA3 UART1.
 *   WC  CCU (RP2040/Pico 2 W): RS-485 -> UART1 (GP8/GP9, DE GP7); OLED -> SPI PIO
 *     (GP10..14); W25Q16 + SD -> SPI0 (GP2..6); keyboard/buzzer/LED -> I2C PCF8575
 *     (GP18/19); sensors -> I2C; PSU link -> UART0 (GP0/GP1); WiFi -> CYW43439.
 *   WC  PSU (STM32G030K6): PWR1/PWR2 -> PB4/PB5 PWM; current -> PA1/PA7/PB7 ADC;
 *     battery/12V -> PB1/PB2 ADC; tACC DS18B20 -> PA2/PA3; LEDs RDY/ACC -> PB3/PB6;
 *     CCU link -> PA9/PA10 UART1.
 */

#include "hal.h"

#ifdef HAL_TARGET

#include <string.h>

/* ---- flash (NOR/SD/FRAM) - implement with SPI NOR / SD / FRAM drivers ----- */
hal_flash_t hal_flash_open(hal_flash_kind_t kind, const char *name, uint32_t size)
{
    (void)kind; (void)name; (void)size;
    return NULL;   /* TODO */
}

void hal_flash_close(hal_flash_t f) { (void)f; }
int hal_flash_read(hal_flash_t f, uint32_t a, void *b, uint32_t l)
{ (void)f; (void)a; (void)b; (void)l; return -1; }
int hal_flash_write(hal_flash_t f, uint32_t a, const void *b, uint32_t l)
{ (void)f; (void)a; (void)b; (void)l; return -1; }
int hal_flash_erase(hal_flash_t f, uint32_t a, uint32_t l)
{ (void)f; (void)a; (void)l; return -1; }
uint32_t hal_flash_size(hal_flash_t f) { (void)f; return 0; }

/* ---- UART ---- */
hal_uart_t hal_uart_open(uint8_t node_addr) { (void)node_addr; return NULL; }
void hal_uart_set_rx_cb(hal_uart_t u, hal_uart_rx_cb_t cb, void *ctx)
{ (void)u; (void)cb; (void)ctx; }
int hal_uart_write(hal_uart_t u, const uint8_t *d, uint32_t l)
{ (void)u; (void)d; (void)l; return -1; }
uint8_t hal_uart_addr(hal_uart_t u) { (void)u; return 0; }
void hal_uart_close(hal_uart_t u) { (void)u; }

/* ---- ADC ---- */
int16_t hal_adc_read(hal_adc_channel_t ch) { (void)ch; return 0; }
int16_t hal_adc_read_indexed(hal_adc_channel_t ch, uint8_t index)
{ (void)ch; (void)index; return 0; }

/* ---- outputs ---- */
void hal_output_set(hal_output_t o, uint16_t v) { (void)o; (void)v; }
void hal_output_set_indexed(hal_output_t o, uint8_t i, uint16_t v)
{ (void)o; (void)i; (void)v; }
uint16_t hal_output_get(hal_output_t o) { (void)o; return 0; }
uint16_t hal_output_get_indexed(hal_output_t o, uint8_t i)
{ (void)o; (void)i; return 0; }

/* ---- clock ---- */
uint32_t hal_sim_time_ms(void) { return 0; }
void hal_sim_scale_set(uint32_t s) { (void)s; }
uint32_t hal_sim_scale_get(void) { return 100; }

void hal_host_init(struct rs485_bus *bus, struct world *world)
{ (void)bus; (void)world; }

#endif /* HAL_TARGET */
