/*
 * RP2350 (Pico 2 W) RS-485 UART driver, Pico SDK + IRQ-filled RX ring.
 *
 * Pins are the compile-time defaults chosen for the CCU; they must be confirmed
 * against the CCU schematic before silicon bring-up:
 *   UART1 TX = GP8, RX = GP9, RS-485 DE = GP7.
 * The PSU link is a separate UART (UART0 GP0/GP1) and is not wired here.
 *
 * The RX interrupt fills a fixed ring (IRR_UART_RX_RING_BYTES, 128 bytes = three
 * worst-case 41-byte frames). TX is polled and DE is released when the UART
 * busy flag clears after the last byte. This is a real driver, but it has not
 * been verified on a board.
 */

#include "hal/include/uart_driver.h"

#include "hardware/gpio.h"
#include "hardware/irq.h"
#include "hardware/uart.h"
#include "pico/stdlib.h"

#define CCU_UART uart1
#define CCU_UART_IRQ UART1_IRQ
#define CCU_TX_PIN 8
#define CCU_RX_PIN 9
#define CCU_DE_PIN 7

#define CCU_RX_RING_BYTES 128u

static uint8_t g_rx_ring[CCU_RX_RING_BYTES];
static volatile uint16_t g_rx_head;
static volatile uint16_t g_rx_tail;
static bool g_initialized;
static bool g_de;

static void ccu_uart_irq(void)
{
    while (uart_is_readable(CCU_UART)) {
        uint8_t b = (uint8_t)uart_getc(CCU_UART);
        uint16_t next = (uint16_t)((g_rx_head + 1u) % CCU_RX_RING_BYTES);
        if (next != g_rx_tail) {
            g_rx_ring[g_rx_head] = b;
            g_rx_head = next;
        }
        /* else: ring overrun, byte dropped (visible as a frame error). */
    }
}

static void ccu_init(void)
{
    if (g_initialized) {
        return;
    }
    g_initialized = true;

    uart_init(CCU_UART, 115200);
    gpio_set_function(CCU_TX_PIN, GPIO_FUNC_UART);
    gpio_set_function(CCU_RX_PIN, GPIO_FUNC_UART);
    uart_set_format(CCU_UART, 8, 1, UART_PARITY_NONE);
    uart_set_fifo_enabled(CCU_UART, true);

    gpio_init(CCU_DE_PIN);
    gpio_set_dir(CCU_DE_PIN, GPIO_OUT);
    gpio_put(CCU_DE_PIN, 0);

    irq_add_shared_handler(CCU_UART_IRQ, ccu_uart_irq,
                           PICO_SHARED_IRQ_HANDLER_DEFAULT_ORDER_PRIORITY);
    irq_set_enabled(CCU_UART_IRQ, true);
    uart_set_irq_enables(CCU_UART, false, true);
}

static void ccu_set_de(void *ctx, bool assert)
{
    (void)ctx;
    gpio_put(CCU_DE_PIN, assert ? 1 : 0);
    g_de = assert;
}

static bool ccu_tx_busy(void *ctx)
{
    (void)ctx;
    if (uart_get_hw(CCU_UART)->fr & UART_UARTFR_BUSY_BITS) {
        return true;
    }
    if (g_de) {
        gpio_put(CCU_DE_PIN, 0);
        g_de = false;
    }
    return false;
}

static void ccu_tx_byte(void *ctx, uint8_t b)
{
    (void)ctx;
    while (!uart_is_writable(CCU_UART)) {
    }
    uart_putc_raw(CCU_UART, (char)b);
}

static size_t ccu_rx_available(void *ctx)
{
    (void)ctx;
    return (size_t)((g_rx_head + CCU_RX_RING_BYTES - g_rx_tail) % CCU_RX_RING_BYTES);
}

static uint8_t ccu_rx_read(void *ctx)
{
    (void)ctx;
    if (g_rx_tail == g_rx_head) {
        return 0u;
    }
    uint8_t b = g_rx_ring[g_rx_tail];
    g_rx_tail = (uint16_t)((g_rx_tail + 1u) % CCU_RX_RING_BYTES);
    return b;
}

static const irr_uart_driver_t g_driver = {
    NULL,
    ccu_set_de,
    ccu_tx_busy,
    ccu_tx_byte,
    ccu_rx_available,
    ccu_rx_read,
};

const irr_uart_driver_t *irr_platform_uart_driver(void)
{
    ccu_init();
    return &g_driver;
}
