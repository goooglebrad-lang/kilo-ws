/* PC (pump controller) safe-output skeleton main.
 *
 * At reset all GPIOs are in a de-energized/analog state, so no output can be
 * driven high before the application configures it. The skeleton starts a
 * single idle application task; actuator/pressure/flow logic lands at S10.
 */

#include "FreeRTOS.h"
#include "task.h"

#include "controllers/pc/pc_controller.h"
#include "hal/mcu/codec_exercise.h"
#include "hal/mcu/link_exercise.h"
#include "hal/mcu/node_exercise.h"

extern int irr_pc_selfcheck(void);
extern int irr_scheduler_selfcheck(void);
extern int irr_moisture_selfcheck(void);
extern int irr_standalone_selfcheck(void);
extern int irr_maintenance_selfcheck(void);
extern int irr_calibration_selfcheck(void);
extern int irr_local_ui_selfcheck(void);

static void vApplicationTask(void *pvParameters)
{
    (void)pvParameters;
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
    xTaskCreate(vApplicationTask, "pc_app", 256, NULL, 1, NULL);
    vTaskStartScheduler();

    for (;;) {
    }
}
