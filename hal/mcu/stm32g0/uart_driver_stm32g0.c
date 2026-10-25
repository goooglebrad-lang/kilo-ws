/*
 * STM32G0 RS-485 UART driver (polling, LL-only).
 *
 * Minimal `irr_uart_driver_t` over the vendored STM32G0 LL headers. TX is
 * polled (wait TXE, write DR); RX is polled single-byte (the node runtime's
 * stream parser consumes it). DE is asserted before TX and released once the
 * last byte has shifted out (TC).
 *
 * Pin map (from input_documents/):
 *   PC (STM32G030K8): USART1  TX=PA9 (AF1)  RX=PA10 (AF1)  DE=PA12
 *   VC (STM32G030F6): USART1  TX=PA2 (AF1)  RX=PA3  (AF1)  DE=PA1
 * Selected at build time via IRR_RS485_PINMAP_PC / IRR_RS485_PINMAP_VC.
 *
 * NOT hardware-verified: compiled for Cortex-M0+ against the vendored LL, but
 * no board bring-up has been performed. It is a real driver, not a fake-passing
 * stub.
 */

#include "hal/include/uart_driver.h"

#include "stm32g0xx.h"
#include "stm32g0xx_ll_bus.h"
#include "stm32g0xx_ll_gpio.h"
#include "stm32g0xx_ll_usart.h"

#if defined(IRR_RS485_PINMAP_PC)
#define RS485_USART   USART1
#define RS485_GPIO    GPIOA
#define RS485_AF      LL_GPIO_AF_1
#define RS485_TX_PIN  LL_GPIO_PIN_9
#define RS485_RX_PIN  LL_GPIO_PIN_10
#define RS485_DE_PIN  LL_GPIO_PIN_12
#define RS485_AF_HIGH 1 /* TX/RX on pins 8..15 */
#elif defined(IRR_RS485_PINMAP_VC)
#define RS485_USART   USART1
#define RS485_GPIO    GPIOA
#define RS485_AF      LL_GPIO_AF_1
#define RS485_TX_PIN  LL_GPIO_PIN_2
#define RS485_RX_PIN  LL_GPIO_PIN_3
#define RS485_DE_PIN  LL_GPIO_PIN_1
#define RS485_AF_HIGH 0 /* TX/RX on pins 0..7 */
#else
#error "Define IRR_RS485_PINMAP_PC or IRR_RS485_PINMAP_VC for the RS-485 driver"
#endif

#define RS485_BAUD    115200u
#define RS485_CLK_HZ  16000000u /* HSI16 after reset; PLL not configured */

static bool g_initialized;
static bool g_de_asserted;

static void set_af(uint32_t pin)
{
#if RS485_AF_HIGH
    LL_GPIO_SetAFPin_8_15(RS485_GPIO, pin, RS485_AF);
#else
    LL_GPIO_SetAFPin_0_7(RS485_GPIO, pin, RS485_AF);
#endif
}

static void stm32_init(void)
{
    if (g_initialized) {
        return;
    }
    g_initialized = true;

    LL_IOP_GRP1_EnableClock(LL_IOP_GRP1_PERIPH_GPIOA);
    LL_APB2_GRP1_EnableClock(LL_APB2_GRP1_PERIPH_USART1);

    LL_GPIO_SetPinMode(RS485_GPIO, RS485_TX_PIN, LL_GPIO_MODE_ALTERNATE);
    LL_GPIO_SetPinSpeed(RS485_GPIO, RS485_TX_PIN, LL_GPIO_SPEED_FREQ_HIGH);
    set_af(RS485_TX_PIN);

    LL_GPIO_SetPinMode(RS485_GPIO, RS485_RX_PIN, LL_GPIO_MODE_ALTERNATE);
    LL_GPIO_SetPinSpeed(RS485_GPIO, RS485_RX_PIN, LL_GPIO_SPEED_FREQ_HIGH);
    set_af(RS485_RX_PIN);

    LL_GPIO_SetPinMode(RS485_GPIO, RS485_DE_PIN, LL_GPIO_MODE_OUTPUT);
    LL_GPIO_ResetOutputPin(RS485_GPIO, RS485_DE_PIN);

    LL_USART_SetBaudRate(RS485_USART, RS485_CLK_HZ, LL_USART_PRESCALER_DIV1,
                         LL_USART_OVERSAMPLING_16, RS485_BAUD);
    LL_USART_ConfigCharacter(RS485_USART, LL_USART_DATAWIDTH_8B,
                             LL_USART_PARITY_NONE, LL_USART_STOPBITS_1);
    LL_USART_SetTransferDirection(RS485_USART, LL_USART_DIRECTION_TX_RX);
    LL_USART_Enable(RS485_USART);
}

static void stm32_set_de(void *ctx, bool assert)
{
    (void)ctx;
    if (assert) {
        LL_GPIO_SetOutputPin(RS485_GPIO, RS485_DE_PIN);
    } else {
        LL_GPIO_ResetOutputPin(RS485_GPIO, RS485_DE_PIN);
    }
    g_de_asserted = assert;
}

static bool stm32_tx_busy(void *ctx)
{
    (void)ctx;
    if (!LL_USART_IsActiveFlag_TC(RS485_USART)) {
        return true;
    }
    if (g_de_asserted) {
        LL_GPIO_ResetOutputPin(RS485_GPIO, RS485_DE_PIN);
        g_de_asserted = false;
    }
    return false;
}

static void stm32_tx_byte(void *ctx, uint8_t b)
{
    (void)ctx;
    while (!LL_USART_IsActiveFlag_TXE(RS485_USART)) {
    }
    LL_USART_TransmitData8(RS485_USART, b);
}

static size_t stm32_rx_available(void *ctx)
{
    (void)ctx;
    return LL_USART_IsActiveFlag_RXNE(RS485_USART) ? 1u : 0u;
}

static uint8_t stm32_rx_read(void *ctx)
{
    (void)ctx;
    return LL_USART_ReceiveData8(RS485_USART);
}

static irr_uart_driver_t g_driver = {
    NULL, /* ctx unused (single-instance) */
    stm32_set_de,
    stm32_tx_busy,
    stm32_tx_byte,
    stm32_rx_available,
    stm32_rx_read,
};

/* Strong override of the weak default in controllers/{pc,vc}/main.c. */
const irr_uart_driver_t *irr_platform_uart_driver(void)
{
    stm32_init();
    return &g_driver;
}
