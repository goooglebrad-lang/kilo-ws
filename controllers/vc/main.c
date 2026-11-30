/**
 * @file main.c
 * @brief VC (valve controller) firmware entry point and RTOS application task.
 * @req VC-T-001
 * @req SYS-T-017
 *
 * The valve MOSFET driver is de-energized at reset, so the valve is OFF
 * (fail-closed) until the application drives it. The application task runs the
 * boot self-checks, then — when a UART/RS-485 driver is present — polls the
 * portable node runtime (`irr_node_tick`) and advances the VC core
 * (`irr_vc_step`) every 1 ms. The STM32 LL UART driver is supplied by the weak
 * `irr_platform_uart_driver()` (NULL until hardware bring-up).
 */

#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "controllers/vc/vc_controller.h"
#include "controllers/vc/vc_node.h"
#include "hal/include/uart_driver.h"
#include "hal/mcu/codec_exercise.h"
#include "hal/mcu/link_exercise.h"
#include "hal/mcu/node_exercise.h"
#include "hal/mcu/uart_byte_link.h"
#include "shared/comm/node_identity.h"

extern int irr_vc_selfcheck(void);

/* Compile-time default identity; overridden by a valid record in local flash. */
/** @brief Compile-time default serial number. */
#define VC_DEFAULT_SERIAL 1u
/** @brief Compile-time default RS-485 address. */
#define VC_DEFAULT_ADDRESS 1u
/** @brief Lease granted by an OPEN (60 s). */
#define VC_LEASE_US 60000000 /* 60 s */

/**
 * @brief Platform UART/RS-485 driver, provided by the STM32 LL driver at
 *        hardware bring-up.
 *
 * Weak default returns NULL: no driver -> no bus to poll.
 *
 */
__attribute__((weak)) const irr_uart_driver_t *irr_platform_uart_driver(void)
{
    return NULL;
}

/**
 * @brief Node-identity flash media (STM internal flash, read-only).
 *
 * Weak default returns NULL: no flash -> the compile-time defaults above are
 * used.
 *
 */
__attribute__((weak)) const irr_media_t *irr_platform_flash_media(void)
{
    return NULL;
}

static irr_vc_t g_vc;
static irr_vc_node_ctx_t g_vc_ctx;
static irr_node_t g_node;
static irr_byte_link_t g_link;
static irr_uart_byte_link_ctx_t g_uart_ctx;
static uint8_t g_addr;
static irr_tick_clock_t g_clock;
_Static_assert(sizeof(TickType_t) == sizeof(uint32_t), "32-bit RTOS tick required");
_Static_assert(configTICK_RATE_HZ == 1000, "1 ms RTOS tick required");

/**
 * @brief Resolve this node's RS-485 identity: flash record first, else
 *        compile-time defaults.
 * @param serial   Receives the serial number.
 * @param address  Receives the RS-485 address.
 */
static void resolve_identity(uint32_t *serial, uint8_t *address)
{
    const irr_media_t *media = irr_platform_flash_media();
    irr_node_identity_t id;

    *serial = VC_DEFAULT_SERIAL;
    *address = VC_DEFAULT_ADDRESS;
    if (media != NULL && irr_node_identity_load_role(media, 0u, IRR_DEV_ROLE_VC, &id)) {
        *serial = id.serial;
        *address = id.address;
    }
}

/** @brief Current monotonic time derived from the 1 ms RTOS tick. */
static irr_time_us monotonic_us(void)
{
    return irr_time_tick_ms(&g_clock, (uint32_t)xTaskGetTickCount());
}

/**
 * @brief Fill a VC input sample with the current bring-up placeholder values.
 * @param in   Inputs structure to fill.
 * @param now  Current monotonic time.
 */
static void fill_inputs(irr_vc_inputs_t *in, irr_time_us now)
{
    memset(in, 0, sizeof(*in));
    in->feedback_supported = false;
    in->coil_current_ma.quality = IRR_QUALITY_VALID;
    in->coil_ok = true;
    in->supply_mv.quality = IRR_QUALITY_VALID;
    in->supply_ok = true;
    in->now_us = now;
}

/**
 * @brief VC application task: boot self-checks, then 1 ms control loop.
 * @param pvParameters  Unused FreeRTOS task parameter.
 */
static void vApplicationTask(void *pvParameters)
{
    (void)pvParameters;
    const irr_uart_driver_t *drv;
    irr_vc_config_t cfg;

    volatile int codec_ok = irr_codec_selfcheck();
    volatile int link_ok = irr_link_selfcheck();
    volatile int node_ok = irr_node_runtime_selfcheck();
    volatile int vc_ok = irr_vc_selfcheck();
    (void)codec_ok;
    (void)link_ok;
    (void)node_ok;
    (void)vc_ok;

    irr_vc_config_default(&cfg);
    irr_vc_init(&g_vc, &cfg);
    {
        uint32_t serial;
        uint8_t address;
        resolve_identity(&serial, &address);
        g_addr = address;
        g_vc_ctx.serial = serial;
    }
    irr_vc_boot(&g_vc, g_addr, 0u);
    g_vc_ctx.core = &g_vc;
    g_vc_ctx.lease_us = VC_LEASE_US;

    drv = irr_platform_uart_driver();
    if (drv != NULL) {
        irr_uart_byte_link_init(&g_link, &g_uart_ctx, drv);
        irr_node_init(&g_node, &g_link, g_addr, irr_vc_node_apply, &g_vc_ctx);
    }

    for (;;) {
        if (drv != NULL) {
            irr_time_us now = monotonic_us();
            irr_vc_inputs_t in;
            irr_vc_outputs_t out;
            irr_node_tick(&g_node, now);
            fill_inputs(&in, now);
            irr_vc_step(&g_vc, &in, &out);
        }
        vTaskDelay(pdMS_TO_TICKS(1));
    }
}

/**
 * @brief FreeRTOS stack-overflow hook: disable interrupts and halt.
 */
void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName)
{
    (void)xTask;
    (void)pcTaskName;
    taskDISABLE_INTERRUPTS();
    for (;;) {
    }
}

/* Static task storage (configSUPPORT_DYNAMIC_ALLOCATION = 0). */
static StaticTask_t g_app_tcb;
static StackType_t g_app_stack[256];

/**
 * @brief Create the static application task and start the RTOS scheduler.
 */
int main(void)
{
    (void)xTaskCreateStatic(vApplicationTask, "vc_app", 256, NULL, 1,
                            g_app_stack, &g_app_tcb);
    vTaskStartScheduler();

    for (;;) {
    }
}
