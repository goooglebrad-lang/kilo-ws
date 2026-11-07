/**
 * @file FreeRTOSConfig.h
 * @brief Shared FreeRTOS configuration for STM32G0 target skeletons.
 *
 * Values that differ per target (heap size, CPU clock) are supplied as compile
 * definitions and defaulted here so the header remains usable standalone.
 *
 * The skeleton boots from the reset default HSI16 clock (SystemInit is a
 * no-op until the LL clock driver lands); configCPU_CLOCK_HZ is therefore 16 MHz.
 */

#ifndef configCPU_CLOCK_HZ
#define configCPU_CLOCK_HZ 16000000UL
#endif

/* The STM32G0 targets use static allocation only (S39): no heap reserve, so
 * the ~4 KiB that heap_4 used to occupy in .bss is returned to the
 * application. The CCU (RP2350) has its own dynamic-heap config. */
#ifndef configTOTAL_HEAP_SIZE
#define configTOTAL_HEAP_SIZE 0
#endif

#define configUSE_PREEMPTION 1
#define configUSE_PORT_OPTIMISED_TASK_SELECTION 0
#define configENABLE_MPU 0
#define configUSE_MPU_WRAPPERS_V1 0
#define configUSE_TICKLESS_IDLE 0
#define configTICK_RATE_HZ 1000
#define configMAX_PRIORITIES 5
#define configMINIMAL_STACK_SIZE 128
#define configMAX_TASK_NAME_LEN 16
#define configUSE_16_BIT_TICKS 0
#define configIDLE_SHOULD_YIELD 1
#define configUSE_MUTEXES 1
#define configUSE_RECURSIVE_MUTEXES 0
#define configUSE_COUNTING_SEMAPHORES 1
#define configQUEUE_REGISTRY_SIZE 8
#define configUSE_TASK_NOTIFICATIONS 1
#define configSUPPORT_STATIC_ALLOCATION 1
#define configSUPPORT_DYNAMIC_ALLOCATION 0
#define configCHECK_FOR_STACK_OVERFLOW 2
#define configUSE_MALLOC_FAILED_HOOK 0
#define configUSE_IDLE_HOOK 0
#define configUSE_TICK_HOOK 0
#define configUSE_TIMERS 1
#define configTIMER_TASK_PRIORITY 2
#define configTIMER_QUEUE_LENGTH 4
#define configTIMER_TASK_STACK_DEPTH 128

/**
 * @brief Cortex-M0+ NVIC priority configuration (2 implemented priority bits).
 *
 * Unmasked priorities are shifted into the implemented high bits so the
 * kernel sees the intended preemption levels.
 */
#define configPRIO_BITS 2
#define configLIBRARY_LOWEST_INTERRUPT_PRIORITY 3
#define configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY 1
#define configKERNEL_INTERRUPT_PRIORITY \
    (configLIBRARY_LOWEST_INTERRUPT_PRIORITY << (8 - configPRIO_BITS))
#define configMAX_SYSCALL_INTERRUPT_PRIORITY \
    (configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY << (8 - configPRIO_BITS))

#define INCLUDE_vTaskPrioritySet 1
#define INCLUDE_uxTaskPriorityGet 1
#define INCLUDE_vTaskDelete 1
#define INCLUDE_vTaskSuspend 1
#define INCLUDE_vTaskDelayUntil 1
#define INCLUDE_vTaskDelay 1

/**
 * @brief Trap a failed FreeRTOS assertion by disabling interrupts and spinning.
 */
#define configASSERT(x)             \
    if ((x) == 0) {                 \
        taskDISABLE_INTERRUPTS();   \
        for (;;) {                  \
        }                           \
    }
