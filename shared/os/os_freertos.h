/*
 * OS abstraction - FreeRTOS mapping (target MCU backend).
 *
 * Include this header (instead of os.h's pthread backend) when building for the
 * target. It maps the os_* API onto the real FreeRTOS API. The firmware code
 * therefore never needs to know whether it runs on the host or on the MCU.
 *
 * Usage on target:
 *   1. Add this directory to the include path AFTER FreeRTOS headers.
 *   2. Compile shared/os/os_freertos.c (thin wrappers) instead of os_host.c.
 */

#ifndef OS_FREERTOS_H
#define OS_FREERTOS_H

#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "semphr.h"

#ifdef __cplusplus
extern "C" {
#endif

#define OS_OK       0
#define OS_TIMEOUT  1
#define OS_ERR      2
#define OS_WAIT_FOREVER portMAX_DELAY

typedef void (*os_task_fn_t)(void *param);

typedef TaskHandle_t   os_task_t;
typedef QueueHandle_t  os_queue_t;
typedef SemaphoreHandle_t os_sem_t;
typedef SemaphoreHandle_t os_mutex_t;

void os_init(void);
void os_start_scheduler(void);
void os_task_create(os_task_fn_t fn, const char *name, uint32_t stack_depth,
                    void *param, uint32_t priority, os_task_t *handle);
void     os_task_delay(uint32_t ms);
void     os_task_delay_until(uint32_t *prev_wake_ms, uint32_t period_ms);
uint32_t os_tick_ms(void);

os_queue_t os_queue_create(uint32_t item_size, uint32_t max_items);
int os_queue_send(os_queue_t q, const void *item, uint32_t wait_ms);
int os_queue_recv(os_queue_t q, void *item, uint32_t wait_ms);
uint32_t   os_queue_count(os_queue_t q);

os_sem_t os_sem_create(void);
int os_sem_give(os_sem_t s);
int os_sem_take(os_sem_t s, uint32_t wait_ms);

os_mutex_t os_mutex_create(void);
int os_mutex_lock(os_mutex_t m, uint32_t wait_ms);
int os_mutex_unlock(os_mutex_t m);

#ifdef __cplusplus
}
#endif

#endif /* OS_FREERTOS_H */
