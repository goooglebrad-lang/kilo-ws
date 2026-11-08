/*
 * Stalled-worker detection (S19).
 *
 * A higher-priority monitor task observes a worker heartbeat; when the worker
 * stops making progress (simulated by self-termination), the monitor flags the
 * stall rather than silently bypassing the core. On target this same contract
 * is enforced by a hardware watchdog; on the host the software heartbeat
 * monitor stands in for it (the FreeRTOS V11 POSIX port hangs when the
 * software-timer daemon starts first, so configUSE_TIMERS stays 0 here).
 */
// Requirements: SYS-T-013

#include "FreeRTOS.h"
#include "task.h"

#include <unistd.h>

static volatile int g_heartbeat = 0;
static volatile int g_stalled = 0;

static void vWorkerTask(void *pvParameters)
{
    (void)pvParameters;
    g_heartbeat++;
    vTaskDelay(pdMS_TO_TICKS(10));
    g_heartbeat++;
    /* Simulate a crash: terminate without further progress. */
    vTaskDelete(NULL);
}

static void vMonitorTask(void *pvParameters)
{
    (void)pvParameters;
    vTaskDelay(pdMS_TO_TICKS(30));
    int hb1 = g_heartbeat;
    vTaskDelay(pdMS_TO_TICKS(30));
    int hb2 = g_heartbeat;
    if (hb1 != 0 && hb1 == hb2) {
        g_stalled = 1;
    }

    /* Exit directly with the verdict; the POSIX port's scheduler shutdown is
     * racy, so do not rely on vTaskEndScheduler() here. */
    _exit(g_stalled ? 0 : 1);
}

int main(void)
{
    if (xTaskCreate(vWorkerTask, "worker", 4096, NULL, 1, NULL) != pdPASS) {
        return 1;
    }
    if (xTaskCreate(vMonitorTask, "monitor", 4096, NULL, 2, NULL) != pdPASS) {
        return 1;
    }

    vTaskStartScheduler();

    /* Unreachable: vMonitorTask exits the process with the verdict. */
    return 1;
}
