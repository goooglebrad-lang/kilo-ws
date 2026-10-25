/* PC (pump controller) main.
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
#include "shared/control/calibration.h"
#include "shared/control/local_ui.h"
#include "shared/control/maintenance.h"
#include "shared/control/standalone.h"

extern int irr_pc_selfcheck(void);
extern int irr_scheduler_selfcheck(void);
extern int irr_moisture_selfcheck(void);
extern int irr_standalone_selfcheck(void);
extern int irr_maintenance_selfcheck(void);
extern int irr_calibration_selfcheck(void);
extern int irr_local_ui_selfcheck(void);

/* Compile-time default identity; overridden by a valid record in local flash. */
#define PC_DEFAULT_SERIAL 1u
#define PC_DEFAULT_ADDRESS 1u

/* Platform UART/RS-485 driver, provided by the STM32 LL driver at hardware
 * bring-up. Weak default returns NULL: no driver -> no bus to poll. */
__attribute__((weak)) const irr_uart_driver_t *irr_platform_uart_driver(void)
{
    return NULL;
}

/* Node-identity flash media (STM internal flash, read-only). Weak default
 * returns NULL: no flash -> the compile-time defaults above are used. */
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
static irr_standalone_t g_standalone;
static irr_calibration_t g_cal;
static irr_local_ui_t g_ui;
static irr_maintenance_t g_maint;

/* Resolve this node's RS-485 identity: flash record first, else compile-time
 * defaults. */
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

static irr_time_us monotonic_us(void)
{
    return (irr_time_us)xTaskGetTickCount() * 1000u; /* 1 ms tick */
}

static void fill_inputs(irr_pc_inputs_t *in, irr_time_us now)
{
    memset(in, 0, sizeof(*in));
    in->pressure_in_pa.value = 0;
    in->pressure_in_pa.quality = IRR_QUALITY_VALID;
    in->pressure_out_pa.value = 0;
    in->pressure_out_pa.quality = IRR_QUALITY_VALID;
    in->flow_lps.value = 0;
    in->flow_lps.quality = IRR_QUALITY_VALID;
    in->tank_level.value = 1000;
    in->tank_level.quality = IRR_QUALITY_VALID;
    in->flow_sensor_ok = true;
    in->isolation_available = true;
    in->isolation_verified = true;
    in->now_us = now;
}

static void vApplicationTask(void *pvParameters)
{
    (void)pvParameters;
    const irr_uart_driver_t *drv;
    irr_pc_config_t cfg;

    volatile int codec_ok = irr_codec_selfcheck();
    volatile int link_ok = irr_link_selfcheck();
    volatile int node_ok = irr_node_runtime_selfcheck();
    volatile int pc_ok = irr_pc_selfcheck();
    volatile int sched_ok = irr_scheduler_selfcheck();
    volatile int moist_ok = irr_moisture_selfcheck();
    volatile int standalone_ok = irr_standalone_selfcheck();
    volatile int maint_ok = irr_maintenance_selfcheck();
    volatile int cal_ok = irr_calibration_selfcheck();
    volatile int ui_ok = irr_local_ui_selfcheck();
    (void)codec_ok;
    (void)link_ok;
    (void)node_ok;
    (void)pc_ok;
    (void)sched_ok;
    (void)moist_ok;
    (void)standalone_ok;
    (void)maint_ok;
    (void)cal_ok;
    (void)ui_ok;

    irr_pc_config_default(&cfg);
    irr_pc_init(&g_pc, &cfg);
    irr_pc_reset(&g_pc, 0);
    g_pc_ctx.core = &g_pc;
    {
        uint32_t serial;
        uint8_t address;
        resolve_identity(&serial, &address);
        g_pc_ctx.serial = serial;
        g_addr = address;
    }

    irr_standalone_init(&g_standalone);
    irr_calibration_init(&g_cal);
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

void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName)
{
    (void)xTask;
    (void)pcTaskName;
    taskDISABLE_INTERRUPTS();
    for (;;) {
    }
}

int main(void)
{
    xTaskCreate(vApplicationTask, "pc_app", 256, NULL, 1, NULL);
    vTaskStartScheduler();

    for (;;) {
    }
}
