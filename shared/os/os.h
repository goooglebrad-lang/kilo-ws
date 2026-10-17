#ifndef OS_H
#define OS_H

/*
 * OS abstraction layer.
 *
 * The firmware (controllers, shared libs) uses ONLY this API for concurrency and
 * timing. On the host it is backed by pthreads (os_host.c); on the target MCU
 * it maps 1:1 onto FreeRTOS (see os_freertos.h). The API is deliberately
 * FreeRTOS-shaped so the mapping is mechanical.
 */

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OS_OK       0
#define OS_TIMEOUT  1
#define OS_ERR      2
#define OS_WAIT_FOREVER 0xFFFFFFFFu

typedef void (*os_task_fn_t)(void *param);

typedef struct os_task  *os_task_t;
typedef struct os_queue *os_queue_t;
typedef struct os_sem   *os_sem_t;
typedef struct os_mutex *os_mutex_t;

/* Scheduler / tasks -------------------------------------------------------- */

/* Must be called once before any other os_* call. */
void os_init(void);

/* Blocks forever (host: joins/pauses; FreeRTOS: vTaskStartScheduler). */
void os_start_scheduler(void);

/* Create a task. Matches xTaskCreate(fn, name, stack_depth, param, prio, handle). */
void os_task_create(os_task_fn_t fn, const char *name,
                    uint32_t stack_depth, void *param,
                    uint32_t priority, os_task_t *handle);

void     os_task_delay(uint32_t ms);
void     os_task_delay_until(uint32_t *prev_wake_ms, uint32_t period_ms);
uint32_t os_tick_ms(void);

/* Queues ------------------------------------------------------------------- */

os_queue_t os_queue_create(uint32_t item_size, uint32_t max_items);
int os_queue_send(os_queue_t q, const void *item, uint32_t wait_ms);
int os_queue_recv(os_queue_t q, void *item, uint32_t wait_ms);
uint32_t   os_queue_count(os_queue_t q);

/* Binary / counting semaphore (max count = 1) ------------------------------- */

os_sem_t os_sem_create(void);
int os_sem_give(os_sem_t s);
int os_sem_take(os_sem_t s, uint32_t wait_ms);

/* Mutex -------------------------------------------------------------------- */

os_mutex_t os_mutex_create(void);
int os_mutex_lock(os_mutex_t m, uint32_t wait_ms);
int os_mutex_unlock(os_mutex_t m);

#ifdef __cplusplus
}
#endif

#endif /* OS_H */
