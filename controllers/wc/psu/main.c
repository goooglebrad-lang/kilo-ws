/* PSU (power supply unit) safe-output skeleton main.
 *
 * On reset all downstream rails and the CCU supply are de-energized; the PSU
 * must run its supply checks and authorize rails before enabling them. Power
 * sequencing lands at S09.
 */

#include "FreeRTOS.h"
#include "task.h"

#include "hal/mcu/codec_exercise.h"
#include "hal/mcu/link_exercise.h"
#include "hal/mcu/node_exercise.h"

extern int irr_psu_selfcheck(void);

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
    xTaskCreate(vApplicationTask, "psu_app", 256, NULL, 1, NULL);
    vTaskStartScheduler();

    for (;;) {
    }
}
