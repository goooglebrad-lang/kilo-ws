/*
 * Bounded queue overflow (S19).
 *
 * A queue of fixed depth must reject excess events without corrupting the ones
 * already enqueued. Overflow is detected (the send returns errQUEUE_FULL) and
 * the retained events are drained intact and in order.
 */
// Requirements: SYS-T-013

#include "FreeRTOS.h"
#include "queue.h"
#include "task.h"

#include <unistd.h>

#include "sim/core/engine.h"

#define QUEUE_DEPTH 4
#define TOTAL_POSTS 8

static QueueHandle_t xQueue = NULL;
static volatile int g_drained = 0;
static volatile int g_mismatch = 0;
static volatile int g_overflow_drops = 0;

static void vDrainTask(void *pvParameters)
{
    (void)pvParameters;
    for (int i = 0; i < QUEUE_DEPTH; i++) {
        irr_event_t ev;
        if (xQueueReceive(xQueue, &ev, portMAX_DELAY) != pdTRUE) {
            break;
        }
        g_drained++;
        if (ev.data != (uint32_t)i) {
            g_mismatch = 1;
        }
    }
    /* Exit directly with the verdict; the POSIX port's scheduler shutdown is
     * racy, so do not rely on vTaskEndScheduler() here. */
    _exit((g_drained == QUEUE_DEPTH && g_mismatch == 0 &&
           g_overflow_drops == TOTAL_POSTS - QUEUE_DEPTH) ? 0 : 1);
}

int main(void)
{
    xQueue = xQueueCreate(QUEUE_DEPTH, sizeof(irr_event_t));
    configASSERT(xQueue != NULL);

    if (xTaskCreate(vDrainTask, "drain", 4096, NULL, 1, NULL) != pdPASS) {
        return 1;
    }

    /* Post more than the queue holds, without blocking. */
    for (int i = 0; i < TOTAL_POSTS; i++) {
        irr_event_t ev = {0};
        ev.time = (irr_time_us)(1000 + i);
        ev.priority = IRR_PRIORITY_CONTROL;
        ev.device_id = (uint32_t)i;
        ev.type = IRR_EVENT_TIMER;
        ev.data = (uint32_t)i;
        if (xQueueSend(xQueue, &ev, 0) != pdPASS) {
            g_overflow_drops++;
        }
    }

    vTaskStartScheduler();

    /* Unreachable: vDrainTask exits the process with the verdict. */
    return 1;
}
