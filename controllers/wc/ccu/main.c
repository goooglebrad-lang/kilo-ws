/* WC/CCU firmware entry point (RP2350 / Pico 2 W).
 *
 * Links the full target stack — Pico SDK + cyw43 + lwIP + FreeRTOS — together
 * with the portable WC cores (codec/link/scheduler/history/coordinators).
 * This is a compile + size-check image: the WiFi/lwIP bring-up below
 * initializes the stack, but on-target connectivity (SSID credentials, HTTP
 * bind) is completed at the hardware bring-up step.
 */

#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"

#include "FreeRTOS.h"
#include "task.h"

#include "hal/mcu/codec_exercise.h"
#include "hal/mcu/link_exercise.h"
#include "hal/mcu/node_exercise.h"

extern int irr_wc_coordinator_selfcheck(void);
extern int irr_check_coordinator_selfcheck(void);
extern int irr_history_selfcheck(void);
extern int irr_query_selfcheck(void);
extern int irr_persist_selfcheck(void);
extern int irr_hash_selfcheck(void);
extern int irr_update_selfcheck(void);

static void run_selfchecks(void)
{
    (void)irr_codec_selfcheck();
    (void)irr_link_selfcheck();
    (void)irr_node_runtime_selfcheck();
    (void)irr_wc_coordinator_selfcheck();
    (void)irr_check_coordinator_selfcheck();
    (void)irr_history_selfcheck();
    (void)irr_query_selfcheck();
    (void)irr_persist_selfcheck();
    (void)irr_hash_selfcheck();
    (void)irr_update_selfcheck();
}

static void ccu_main_task(__unused void *params)
{
    /* The real CCU task set (bus master, storage worker, HTTP/SSE server) is
     * created here at the networking step. Keep the scheduler alive now. */
    run_selfchecks();

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName)
{
    (void)xTask;
    (void)pcTaskName;
    for (;;) {
    }
}

int main(void)
{
    stdio_init_all();

    if (cyw43_arch_init() != 0) {
        return 1;
    }

    /* Link the lwIP/cyw43 arch hooks; STA mode + credentials are hardware
     * bring-up concerns, not part of this compile/size image. */
    cyw43_arch_enable_sta_mode();

    xTaskCreate(ccu_main_task, "ccu", 2048, NULL, 1, NULL);
    vTaskStartScheduler();

    for (;;) {
    }
}
