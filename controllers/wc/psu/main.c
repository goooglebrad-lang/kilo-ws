/* PSU (power supply unit) safe-output main.
 *
 * On reset all downstream rails and the CCU supply are de-energized; the PSU
 * must run its supply checks and authorize rails before enabling them. The
 * application task runs the boot self-checks, then drives the portable
 * PsuController each beat with sampled inputs (rail/battery/temperature) and
 * applies its commanded rail enables. The ADC/hardware reads are supplied by a
 * provisional stub here and completed at hardware bring-up.
 */

#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "controllers/wc/psu/psu_runtime.h"
#include "hal/mcu/codec_exercise.h"
#include "hal/mcu/link_exercise.h"
#include "hal/mcu/node_exercise.h"

extern int irr_psu_selfcheck(void);

static void fill_inputs(irr_psu_inputs_c_t *in, uint64_t now_us)
{
    int i;

    memset(in, 0, sizeof(*in));
    for (i = 0; i < 4; i++) {
        in->rail_mv[i] = 12000; /* nominal 12 V, scaled mV */
        in->rail_ma[i] = 100;   /* nominal load */
    }
    in->battery_mv = 12000;
    in->temp_mc = 40000; /* 40 C */
    in->mains_present = true;
    in->ccu_heartbeat_ok = true;
    in->shutdown_requested = false;
    in->update_in_progress = false;
    in->pc_externally_powered = false;
    in->now_us = now_us;
}

static void vApplicationTask(void *pvParameters)
{
    (void)pvParameters;
    volatile int codec_ok = irr_codec_selfcheck();
    volatile int link_ok = irr_link_selfcheck();
    volatile int node_ok = irr_node_runtime_selfcheck();
    volatile int psu_ok = irr_psu_selfcheck();
    (void)codec_ok;
    (void)link_ok;
    (void)node_ok;
    (void)psu_ok;

    irr_psu_runtime_reset();

    for (;;) {
        irr_psu_inputs_c_t in;
        irr_psu_outputs_c_t out;
        uint64_t now = (uint64_t)xTaskGetTickCount() * 1000u;

        fill_inputs(&in, now);
        irr_psu_runtime_step(&in, &out);

        /* `out.rail_enabled` / `out.ccu_boot_enable` are applied to the rail
         * drivers at hardware bring-up. */
        (void)out;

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

/* Static task storage (configSUPPORT_DYNAMIC_ALLOCATION = 0). */
static StaticTask_t g_app_tcb;
static StackType_t g_app_stack[256];

int main(void)
{
    (void)xTaskCreateStatic(vApplicationTask, "psu_app", 256, NULL, 1,
                            g_app_stack, &g_app_tcb);
    vTaskStartScheduler();

    for (;;) {
    }
}
