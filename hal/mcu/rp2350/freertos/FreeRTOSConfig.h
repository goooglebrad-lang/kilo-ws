/**
 * @file FreeRTOSConfig.h
 * @brief FreeRTOS configuration for the WC/CCU on RP2350 (Pico 2 W).
 *
 * Cortex-M33, non-secure / non-TrustZone mode, 150 MHz, with lwIP + cyw43
 * requiring mutexes, counting semaphores, timers and a dynamic heap.
 */

#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

/*-----------------------------------------------------------
 * Port-specific (ARM_CM33_NTZ non-secure) settings.
 *----------------------------------------------------------*/
#define configENABLE_FPU                    0
#define configENABLE_MPU                    0
#define configENABLE_TRUSTZONE              0
#define configRUN_FREERTOS_SECURE_ONLY      0

#define configCPU_CLOCK_HZ                  (150000000UL)
#define configSYSTICK_CLOCK_HZ              (configCPU_CLOCK_HZ)

/**
 * @brief RP2350 has 4-bit NVIC priorities.
 *
 * Keep interrupt priorities 0..13 unmasked; mask 14..15 (BASEPRI = 0xE0).
 */
#define configMAX_SYSCALL_INTERRUPT_PRIORITY 0xE0

/*-----------------------------------------------------------
 * Scheduling.
 *----------------------------------------------------------*/
#define configUSE_PREEMPTION                    1
#define configUSE_PORT_OPTIMISED_TASK_SELECTION 1
#define configUSE_TICKLESS_IDLE                 0
#define configTICK_RATE_HZ                      (1000)
#define configMAX_PRIORITIES                    6
#define configMINIMAL_STACK_SIZE                ((unsigned short)256)
#define configMAX_TASK_NAME_LEN                 16
#define configTICK_TYPE_WIDTH_IN_BITS           TICK_TYPE_WIDTH_32_BITS
#define configIDLE_SHOULD_YIELD                 1

/*-----------------------------------------------------------
 * Synchronisation / IPC.
 *----------------------------------------------------------*/
#define configUSE_MUTEXES                       1
#define configUSE_RECURSIVE_MUTEXES             1
#define configUSE_COUNTING_SEMAPHORES           1
#define configQUEUE_REGISTRY_SIZE               8
#define configUSE_TASK_NOTIFICATIONS            1

/*-----------------------------------------------------------
 * Memory allocation (heap_4).
 *----------------------------------------------------------*/
#define configSUPPORT_STATIC_ALLOCATION         0
#define configSUPPORT_DYNAMIC_ALLOCATION        1
#ifndef configTOTAL_HEAP_SIZE
#define configTOTAL_HEAP_SIZE                   ((size_t)(192 * 1024))
#endif

/*-----------------------------------------------------------
 * Hooks / checks.
 *----------------------------------------------------------*/
#define configCHECK_FOR_STACK_OVERFLOW          2
#define configUSE_MALLOC_FAILED_HOOK            0
#define configUSE_IDLE_HOOK                     0
#define configUSE_TICK_HOOK                     0
#define configUSE_DAEMON_TASK_STARTUP_HOOK      0

/*-----------------------------------------------------------
 * Software timers.
 *----------------------------------------------------------*/
#define configUSE_TIMERS                        1
#define configTIMER_TASK_PRIORITY               4
#define configTIMER_QUEUE_LENGTH                16
#define configTIMER_TASK_STACK_DEPTH            (configMINIMAL_STACK_SIZE)

/** @brief Trap a failed FreeRTOS assertion with a breakpoint. */
#define configASSERT(x)                         do { if ((x) == 0) { __asm volatile("bkpt #0"); } } while (0)

/**
 * @brief Compatibility shim for the Pico SDK's async_context_freertos.
 *
 * The SDK uses the pre-V11 macro name portCHECK_IF_IN_ISR (which returned a
 * value); V11's portASSERT_IF_IN_ISR is a no-op, so map to the port's runtime
 * check.
 */
#define portCHECK_IF_IN_ISR()                   (xPortIsInsideInterrupt())

/*-----------------------------------------------------------
 * Optional functions pulled in by lwIP / the WC core.
 *----------------------------------------------------------*/
#define INCLUDE_vTaskPrioritySet                1
#define INCLUDE_uxTaskPriorityGet               1
#define INCLUDE_vTaskDelete                     1
#define INCLUDE_vTaskSuspend                    1
#define INCLUDE_xResumeFromISR                  1
#define INCLUDE_vTaskDelayUntil                 1
#define INCLUDE_vTaskDelay                      1
#define INCLUDE_xTaskGetSchedulerState          1
#define INCLUDE_xTimerPendFunctionCall          1
#define INCLUDE_xSemaphoreGetMutexHolder        1
#define INCLUDE_xTaskGetHandle                  1

#endif /* FREERTOS_CONFIG_H */
