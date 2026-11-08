/*
 * RTOS critical-progress independence (S19).
 *
 * A high-priority control task drives the deterministic event engine from a
 * bounded queue while a low-priority "slow client/storage" task continuously
 * runs. The control task's progress must not depend on the slow task finishing:
 * preemption lets it complete its event workload even while the slow task keeps
 * yielding. This is real-time integration only; it makes no claim about
 * deterministic interleaving or accelerated time.
 */
// Requirements: SYS-T-013

#include "FreeRTOS.h"
#include "queue.h"
#include "task.h"

#include <unistd.h>

#include "sim/core/engine.h"

#define EVENT_COUNT 8

static QueueHandle_t xQueue = NULL;
static irr_engine_t xEngine;
static volatile int g_slow_count = 0;

static void vSlowTask(void *pvParameters)
{
    (void)pvParameters;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1));
        g_slow_count++;
    }
}

static void vControlTask(void *pvParameters)
{
    (void)pvParameters;

    /* Let the slow task run briefly first, so its progress is observable. */
    vTaskDelay(pdMS_TO_TICKS(5));

    irr_event_t ev;
    for (int i = 0; i < EVENT_COUNT; i++) {
        if (xQueueReceive(xQueue, &ev, portMAX_DELAY) != pdTRUE) {
            break;
        }
        (void)irr_engine_schedule(&xEngine, &ev, NULL);
    }

    while (irr_engine_advance(&xEngine, &ev) == IRR_ENGINE_OK) {
    }

    /* Exit directly with the verdict; the POSIX port's scheduler shutdown is
     * racy, so do not rely on vTaskEndScheduler() here. */
    _exit((irr_engine_trace_count(&xEngine) == EVENT_COUNT && g_slow_count != 0) ? 0 : 1);
}

int main(void)
{
    irr_engine_init(&xEngine);

    xQueue = xQueueCreate(EVENT_COUNT, sizeof(irr_event_t));
    configASSERT(xQueue != NULL);

    if (xTaskCreate(vSlowTask, "slow", 4096, NULL, 1, NULL) != pdPASS) {
        return 1;
    }
    if (xTaskCreate(vControlTask, "control", 4096, NULL, 2, NULL) != pdPASS) {
        return 1;
    }

    for (int i = 0; i < EVENT_COUNT; i++) {
        irr_event_t ev = {0};
        ev.time = (irr_time_us)(1000 + i);
        ev.priority = IRR_PRIORITY_CONTROL;
        ev.device_id = (uint32_t)i;
        ev.type = IRR_EVENT_TIMER;
        ev.data = (uint32_t)i;
        (void)xQueueSend(xQueue, &ev, portMAX_DELAY);
    }

    vTaskStartScheduler();

    /* Unreachable: vControlTask exits the process with the verdict. */
    return 1;
}
