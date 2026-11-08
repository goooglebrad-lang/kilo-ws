/**
 * @file main.c
 * @brief PC (pump controller) firmware entry point and RTOS application task.
 * @req PC-T-004
 * @req SYS-T-017
 *
 * At reset all GPIOs are in a de-energized/analog state, so no output can be
 * driven high before the application configures it. The application task runs
 * the boot self-checks, then — when a UART/RS-485 driver is present — polls the
 * portable node runtime (`irr_node_tick`) and advances the PC core
 * (`irr_pc_step`) every 1 ms. The STM32 LL UART driver is supplied by the weak
 * `irr_platform_uart_driver()` (NULL until hardware bring-up), so without it
 * the task idles with every output de-energized.
 */

#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "controllers/pc/pc_controller.h"
#include "controllers/pc/pc_node.h"
#include "hal/include/uart_driver.h"
#include "hal/mcu/codec_exercise.h"
#include "hal/mcu/link_exercise.h"
#include "hal/mcu/node_exercise.h"
#include "hal/mcu/uart_byte_link.h"
#include "shared/comm/node_identity.h"
#include "shared/control/local_ui.h"
#include "shared/control/maintenance.h"

extern int irr_pc_selfcheck(void);
extern int irr_maintenance_selfcheck(void);
extern int irr_local_ui_selfcheck(void);

/* Compile-time default identity; overridden by a valid record in local flash. */
/** @brief Compile-time default serial number. */
#define PC_DEFAULT_SERIAL 1u
/** @brief Compile-time default RS-485 address. */
#define PC_DEFAULT_ADDRESS 1u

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

static irr_pc_t g_pc;
static irr_pc_node_ctx_t g_pc_ctx;
static irr_node_t g_node;
static irr_byte_link_t g_link;
static irr_uart_byte_link_ctx_t g_uart_ctx;
static uint8_t g_addr;

/* Local PC control modules (S34): instantiated in the live firmware, not only
 * self-checked. Config values (calibration fields, standalone program, tank
 * capacity) arrive over the bus at hardware bring-up; the loop below feeds the
 * modules real runtime state (faults, dose consumption). */
static irr_local_ui_t g_ui;
static irr_maintenance_t g_maint;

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

    *serial = PC_DEFAULT_SERIAL;
    *address = PC_DEFAULT_ADDRESS;
    if (media != NULL && irr_node_identity_load(media, 0u, &id)) {
        *serial = id.serial;
        *address = id.address;
    }
}

/** @brief Current monotonic time derived from the 1 ms RTOS tick. */
static irr_time_us monotonic_us(void)
{
    return (irr_time_us)xTaskGetTickCount() * 1000u; /* 1 ms tick */
}

/**
 * @brief Fill a PC input sample with the current bring-up placeholder values.
 * @param in   Inputs structure to fill.
 * @param now  Current monotonic time.
 */
static void fill_inputs(irr_pc_inputs_t *in, irr_time_us now)
{
    memset(in, 0, sizeof(*in));
    in->pressure_in_pa.value = 0;
    in->pressure_in_pa.quality = IRR_QUALITY_VALID;
    in->pressure_out_pa.value = 0;
    in->pressure_out_pa.quality = IRR_QUALITY_VALID;
    in->flow_lps.value = 0;
    in->flow_lps.quality = IRR_QUALITY_UNSUPPORTED;
    in->tank_level.value = 1000;
    in->tank_level.quality = IRR_QUALITY_VALID;
    in->flow_sensor_ok = false;
    in->isolation_available = true;
    in->isolation_verified = true;
    in->now_us = now;
}

/**
 * @brief PC application task: boot self-checks, then 1 ms control loop.
 * @param pvParameters  Unused FreeRTOS task parameter.
 */
static void vApplicationTask(void *pvParameters)
{
    (void)pvParameters;
    const irr_uart_driver_t *drv;
    irr_pc_config_t cfg;

    volatile int codec_ok = irr_codec_selfcheck();
    volatile int link_ok = irr_link_selfcheck();
    volatile int node_ok = irr_node_runtime_selfcheck();
    volatile int pc_ok = irr_pc_selfcheck();
    volatile int maint_ok = irr_maintenance_selfcheck();
    volatile int ui_ok = irr_local_ui_selfcheck();
    (void)codec_ok;
    (void)link_ok;
    (void)node_ok;
    (void)pc_ok;
    (void)maint_ok;
    (void)ui_ok;

    irr_pc_config_default(&cfg);
    irr_pc_init(&g_pc, &cfg);
    (void)irr_pc_reset(&g_pc, 0); /* fresh OFF state: always permitted */
    g_pc_ctx.core = &g_pc;
    {
        uint32_t serial;
        uint8_t address;
        resolve_identity(&serial, &address);
        g_pc_ctx.serial = serial;
        g_addr = address;
    }

    irr_local_ui_init(&g_ui);
    irr_maint_init(&g_maint, 50000000u); /* 50 L tank */

    drv = irr_platform_uart_driver();
    if (drv != NULL) {
        irr_uart_byte_link_init(&g_link, &g_uart_ctx, drv);
        irr_node_init(&g_node, &g_link, g_addr, irr_pc_node_apply, &g_pc_ctx);
    }

    for (;;) {
        if (drv != NULL) {
            irr_time_us now = monotonic_us();
            irr_pc_inputs_t in;
            irr_pc_outputs_t out;
            irr_node_tick(&g_node, now);
            fill_inputs(&in, now);
            irr_pc_step(&g_pc, &in, &out);

            /* Feed local runtime state to the control modules. */
            irr_local_ui_report_fault(&g_ui, out.fault_latched);
            (void)irr_local_ui_led(&g_ui);
            if (out.dose_complete) {
                irr_maint_record_consumption(&g_maint, out.dose_ul);
            }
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
    (void)xTaskCreateStatic(vApplicationTask, "pc_app", 256, NULL, 1,
                            g_app_stack, &g_app_tcb);
    vTaskStartScheduler();

    for (;;) {
    }
}
