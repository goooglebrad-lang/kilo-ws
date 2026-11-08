/*
 * irrigation-rtos-smoke: minimal FreeRTOS POSIX adapter integration.
 *
 * Verifies that the shared deterministic event engine can be driven from inside
 * a real FreeRTOS task, with a queue delivering timestamped events. This is
 * real-time integration only; it makes no claims about deterministic task
 * interleaving or accelerated time.
 *
 * Note: configUSE_TIMERS is disabled for this smoke run; the FreeRTOS V11.1.0
 * POSIX port hangs when the software-timer daemon becomes the first scheduled
 * task in this minimal setup. The timer/queue/watchdog integration is revisited
 * with the full FreeRTOS consolidation (S19).
 */
// Requirements: SIM-T-005

#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"

#include <unistd.h>

#include "sim/core/engine.h"

#define SMOKE_EVENT_COUNT 4

static QueueHandle_t xEventQueue = NULL;
static irr_engine_t xEngine;

static void vWorkerTask(void *pvParameters)
{
    (void)pvParameters;

    irr_event_t ev;
    for (int i = 0; i < SMOKE_EVENT_COUNT; i++) {
        if (xQueueReceive(xEventQueue, &ev, portMAX_DELAY) != pdTRUE) {
            break;
        }
        irr_engine_schedule(&xEngine, &ev, NULL);
    }

    while (irr_engine_advance(&xEngine, &ev) == IRR_ENGINE_OK) {
    }

    /* Exit directly with the verdict; the POSIX port's scheduler shutdown is
     * racy, so do not rely on vTaskEndScheduler() here. */
    _exit(irr_engine_trace_count(&xEngine) == SMOKE_EVENT_COUNT ? 0 : 1);
}

int main(void)
{
    irr_engine_init(&xEngine);

    xEventQueue = xQueueCreate(SMOKE_EVENT_COUNT, sizeof(irr_event_t));
    configASSERT(xEventQueue != NULL);

    if (xTaskCreate(vWorkerTask, "worker", 4096, NULL, 1, NULL) != pdPASS) {
        return 1;
    }

    /* Post timestamped events before starting the scheduler. */
    for (int i = 0; i < SMOKE_EVENT_COUNT; i++) {
        irr_event_t ev = {0};
        ev.time = (irr_time_us)(1000 + i);
        ev.priority = IRR_PRIORITY_CONTROL;
        ev.device_id = (uint32_t)i;
        ev.type = IRR_EVENT_TIMER;
        ev.data = (uint32_t)i;
        xQueueSend(xEventQueue, &ev, portMAX_DELAY);
    }

    vTaskStartScheduler();

    /* Unreachable: vWorkerTask exits the process with the verdict. */
    return 1;
}
