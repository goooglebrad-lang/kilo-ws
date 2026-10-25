/* VC (valve controller) safe-output skeleton main.
 *
 * The valve MOSFET driver is de-energized at reset, so the valve is OFF
 * (fail-closed) until the application drives it. Valve lease/diagnostics land
 * at S11.
 */

#include "FreeRTOS.h"
#include "task.h"

#include "controllers/vc/vc_controller.h"
#include "hal/mcu/codec_exercise.h"
#include "hal/mcu/link_exercise.h"
#include "hal/mcu/node_exercise.h"

extern int irr_vc_selfcheck(void);

static void vApplicationTask(void *pvParameters)
{
    (void)pvParameters;
    volatile int codec_ok = irr_codec_selfcheck();
    volatile int link_ok = irr_link_selfcheck();
    volatile int node_ok = irr_node_runtime_selfcheck();
    volatile int vc_ok = irr_vc_selfcheck();
    (void)codec_ok;
    (void)link_ok;
    (void)node_ok;
    (void)vc_ok;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));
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
    xTaskCreate(vApplicationTask, "vc_app", 256, NULL, 1, NULL);
    vTaskStartScheduler();

    for (;;) {
    }
}
