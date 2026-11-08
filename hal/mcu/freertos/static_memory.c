/**
 * @file static_memory.c
 * @brief Static FreeRTOS allocation for the STM32G0 targets (S39).
 *
 * configSUPPORT_DYNAMIC_ALLOCATION is 0 on pc/vc/wc_psu and heap_4 is not
 * linked, so the kernel needs caller-provided TCB/stack storage for its idle
 * and timer tasks. Both stacks use the configured word depths; there is no
 * heap reserve and no pvPortMalloc call site on these targets.
 */

// REQ: SYS-T-017

#include "FreeRTOS.h"
#include "task.h"

#if (configSUPPORT_STATIC_ALLOCATION != 1)
#error "static_memory.c requires configSUPPORT_STATIC_ALLOCATION"
#endif

static StaticTask_t g_idle_tcb;
static StackType_t g_idle_stack[configMINIMAL_STACK_SIZE];

/**
 * @brief Provide the storage for the FreeRTOS idle task.
 */
void vApplicationGetIdleTaskMemory(StaticTask_t **ppxIdleTaskTCBBuffer,
                                   StackType_t **ppxIdleTaskStackBuffer,
                                   uint32_t *pulIdleTaskStackSize)
{
    *ppxIdleTaskTCBBuffer = &g_idle_tcb;
    *ppxIdleTaskStackBuffer = g_idle_stack;
    *pulIdleTaskStackSize = (uint32_t)configMINIMAL_STACK_SIZE;
}

#if (configUSE_TIMERS == 1)
static StaticTask_t g_timer_tcb;
static StackType_t g_timer_stack[configTIMER_TASK_STACK_DEPTH];

/**
 * @brief Provide the storage for the FreeRTOS timer service task.
 */
void vApplicationGetTimerTaskMemory(StaticTask_t **ppxTimerTaskTCBBuffer,
                                    StackType_t **ppxTimerTaskStackBuffer,
                                    uint32_t *pulTimerTaskStackSize)
{
    *ppxTimerTaskTCBBuffer = &g_timer_tcb;
    *ppxTimerTaskStackBuffer = g_timer_stack;
    *pulTimerTaskStackSize = (uint32_t)configTIMER_TASK_STACK_DEPTH;
}
#endif
