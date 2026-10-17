/*
 * HAL - host (simulation) backend.
 *
 * Implements the HAL contract for the host build:
 *   - UART  -> shared RS-485 bus model
 *   - ADC   -> world sensor model (with fault injection)
 *   - output-> in-memory actuator state (read back by the world model)
 *   - flash -> file-backed non-volatile storage (NOR/SD/FRAM)
 *   - clock -> world's accelerated simulation time
 */

#include "hal.h"
#include "../sim/bus.h"
#include "../sim/world.h"
#include "../sim/fault.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SIM_DATA_DIR "sim_data"

/* ------------------------------------------------------------------ globals */

static rs485_bus_t *g_bus;
static world_t *g_world;

static uint16_t g_output[HAL_OUT_COUNT][WORLD_MAX_VC];

/* ------------------------------------------------------------------ init   */

/*
 * Bind the host HAL to the simulated RS-485 bus and world model, clear all
 * actuator outputs, and bring up the fault-injection subsystem, attaching it
 * to the bus so injected faults are visible to nodes.
 */
void hal_host_init(rs485_bus_t *bus, world_t *world)
{
    g_bus = bus;
    g_world = world;
    memset(g_output, 0, sizeof(g_output));
    fault_init();
    fault_attach_bus(bus);
}

/* ------------------------------------------------------------------ flash  */

/* File-backed flash descriptor: a FILE* plus the flash size and kind. */
struct hal_flash {
    FILE *f;
    uint32_t size;
    hal_flash_kind_t kind;
};

/*
 * Create the backing file if it does not exist, filling it with 0xFF (erased
 * flash value) up to the requested size. Existing files are left untouched so
 * previously written non-volatile data survives across runs.
 */
static void flash_ensure_file(const char *path, uint32_t size)
{
    FILE *f = fopen(path, "rb");
    if (f) { fclose(f); return; }
    f = fopen(path, "wb");
    if (!f) return;
    uint8_t fill = 0xFF;
    for (uint32_t i = 0; i < size; i++)
        fwrite(&fill, 1, 1, f);
    fclose(f);
}

/*
 * Open (or create) a file-backed flash of the given kind/name/size, returning
 * an opaque handle. The path is derived as sim_data/<name>_<kind>.bin.
 */
hal_flash_t hal_flash_open(hal_flash_kind_t kind, const char *name, uint32_t size)
{
    char path[256];
    const char *kind_str = "nor";
    if (kind == HAL_FLASH_SD) kind_str = "sd";
    else if (kind == HAL_FLASH_FRAM) kind_str = "fram";
    snprintf(path, sizeof(path), SIM_DATA_DIR "/%s_%s.bin", name ? name : "dev", kind_str);

    flash_ensure_file(path, size);

    struct hal_flash *f = (struct hal_flash *)calloc(1, sizeof(*f));
    if (!f) return NULL;
    f->f = fopen(path, "r+b");
    if (!f->f) { free(f); return NULL; }
    f->size = size;
    f->kind = kind;
    return f;
}

/* Close the flash handle and release its resources. */
void hal_flash_close(hal_flash_t f)
{
    if (!f) return;
    if (f->f) fclose(f->f);
    free(f);
}

/* Read len bytes from the given address; bounds-checked, returns 0/-1. */
int hal_flash_read(hal_flash_t f, uint32_t addr, void *buf, uint32_t len)
{
    if (!f || !f->f || addr + len > f->size) return -1;
    if (fseek(f->f, (long)addr, SEEK_SET) != 0) return -1;
    return fread(buf, 1, len, f->f) == len ? 0 : -1;
}

/* Write len bytes at the given address, then flush to the backing file. */
int hal_flash_write(hal_flash_t f, uint32_t addr, const void *buf, uint32_t len)
{
    if (!f || !f->f || addr + len > f->size) return -1;
    if (fseek(f->f, (long)addr, SEEK_SET) != 0) return -1;
    if (fwrite(buf, 1, len, f->f) != len) return -1;
    fflush(f->f);
    return 0;
}

/* Erase len bytes by writing the 0xFF erased-flash value, then flush. */
int hal_flash_erase(hal_flash_t f, uint32_t addr, uint32_t len)
{
    if (!f || !f->f || addr + len > f->size) return -1;
    if (fseek(f->f, (long)addr, SEEK_SET) != 0) return -1;
    uint8_t fill = 0xFF;
    for (uint32_t i = 0; i < len; i++)
        if (fwrite(&fill, 1, 1, f->f) != 1) return -1;
    fflush(f->f);
    return 0;
}

/* Return the configured size of the flash device (0 if handle is NULL). */
uint32_t hal_flash_size(hal_flash_t f)
{
    return f ? f->size : 0;
}

/* ------------------------------------------------------------------ uart   */

/* Host UART descriptor: node address plus the registered RX callback. */
struct hal_uart {
    uint8_t addr;
    hal_uart_rx_cb_t cb;
    void *ctx;
};

/*
 * Open a UART for the given bus address: allocate a descriptor and attach the
 * node to the simulated bus (no callback yet -- set later via
 * hal_uart_set_rx_cb).
 */
hal_uart_t hal_uart_open(uint8_t node_addr)
{
    struct hal_uart *u = (struct hal_uart *)calloc(1, sizeof(*u));
    if (!u) return NULL;
    u->addr = node_addr;
    bus_attach(g_bus, node_addr, NULL, u);
    return u;
}

/*
 * Register the receive callback: store it in the descriptor and re-attach the
 * node to the bus with the new callback so future received bytes are routed
 * here.
 */
void hal_uart_set_rx_cb(hal_uart_t u, hal_uart_rx_cb_t cb, void *ctx)
{
    if (!u) return;
    u->cb = cb;
    u->ctx = ctx;
    bus_attach(g_bus, u->addr, cb, ctx);
}

/* Transmit a frame onto the shared bus from this node; returns bytes written. */
int hal_uart_write(hal_uart_t u, const uint8_t *data, uint32_t len)
{
    if (!u) return -1;
    bus_send(g_bus, u->addr, data, len);
    return (int)len;
}

/* Return the bus address this UART is bound to (0 if NULL). */
uint8_t hal_uart_addr(hal_uart_t u)
{
    return u ? u->addr : 0;
}

/* Detach the node from the bus and free the UART descriptor. */
void hal_uart_close(hal_uart_t u)
{
    if (!u) return;
    bus_detach(g_bus, u->addr);
    free(u);
}

/* ------------------------------------------------------------------ adc    */

/*
 * Apply fault-injection to a raw ADC reading: an open-circuit fault overrides
 * with the configured open value, a short-circuit fault with the short value,
 * otherwise a configurable bias is added.
 */
static int16_t adc_apply_faults(int16_t raw)
{
    if (fault_active(FAULT_SENSOR_OPEN))
        return fault_sensor_open_value();
    if (fault_active(FAULT_SENSOR_SHORT))
        return fault_sensor_short_value();
    return (int16_t)(raw + fault_adc_bias());
}

/* Read an ADC channel (index 0) through the world model + fault injection. */
int16_t hal_adc_read(hal_adc_channel_t ch)
{
    return hal_adc_read_indexed(ch, 0);
}

/*
 * Read an indexed ADC channel: soil-moisture channels are per-valve-controller
 * (index selects the VC), all others are read through the general world model.
 * Fault injection is applied to the result.
 */
int16_t hal_adc_read_indexed(hal_adc_channel_t ch, uint8_t index)
{
    int16_t raw = 0;
    if (ch == HAL_ADC_VC_SOIL_MOIST)
        raw = world_vc_soil_read(g_world, index);
    else
        raw = world_adc_read(g_world, ch);
    return adc_apply_faults(raw);
}

/* ------------------------------------------------------------------ output */

/* Set an actuator output (index 0) to a value, storing it in-memory. */
void hal_output_set(hal_output_t out, uint16_t value)
{
    hal_output_set_indexed(out, 0, value);
}

/* Set an indexed actuator output (bounds-checked), storing it in-memory. */
void hal_output_set_indexed(hal_output_t out, uint8_t index, uint16_t value)
{
    if (out >= HAL_OUT_COUNT || index >= WORLD_MAX_VC)
        return;
    g_output[out][index] = value;
}

/* Read back an actuator output value (index 0). */
uint16_t hal_output_get(hal_output_t out)
{
    return hal_output_get_indexed(out, 0);
}

/* Read back an indexed actuator output value (bounds-checked). */
uint16_t hal_output_get_indexed(hal_output_t out, uint8_t index)
{
    if (out >= HAL_OUT_COUNT || index >= WORLD_MAX_VC)
        return 0;
    return g_output[out][index];
}

/* ------------------------------------------------------------------ clock  */

/* Return the world's accelerated simulation time in milliseconds. */
uint32_t hal_sim_time_ms(void)
{
    return g_world ? g_world->sim_time_ms : 0;
}

/* Set the simulation time scale; 0 is treated as 100% (no acceleration). */
void hal_sim_scale_set(uint32_t scale_percent)
{
    if (g_world)
        g_world->scale_percent = scale_percent ? scale_percent : 100;
}

/* Return the current simulation time scale in percent (default 100). */
uint32_t hal_sim_scale_get(void)
{
    return g_world ? g_world->scale_percent : 100;
}
