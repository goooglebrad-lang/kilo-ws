/**
 * @file startup_stm32g0.c
 * @brief Minimal STM32G0 (Cortex-M0+) startup for the safe-output skeleton
 *        builds.
 *
 * Defines the exception vector table and Reset_Handler. SVC_Handler,
 * PendSV_Handler and SysTick_Handler are provided by the FreeRTOS Cortex-M0
 * port, so they are declared extern here and referenced from the vector table.
 * Peripheral IRQ handlers are weak aliases to Default_Handler; real handlers
 * are installed when the LL drivers and application logic land (S10/S11).
 *
 * On reset the device boots with every GPIO in a de-energized/input state; the
 * application is expected to keep outputs safe until explicitly configured.
 */

#include <stdint.h>

extern unsigned long _estack;
extern unsigned long _sidata;
extern unsigned long _sdata;
extern unsigned long _edata;
extern unsigned long _sbss;
extern unsigned long _ebss;

extern int main(void);
extern void SystemInit(void);

extern void SVC_Handler(void);
extern void PendSV_Handler(void);
extern void SysTick_Handler(void);

void Reset_Handler(void);

/**
 * @brief Trap handler used by every weak exception and IRQ alias.
 */
__attribute__((noreturn)) void Default_Handler(void)
{
    for (;;) {
    }
}

/**
 * @brief Define a weak, noreturn exception handler aliased to Default_Handler.
 * @param name  Handler symbol name.
 */
#define IRQ_WEAK_ALIAS(name) \
    __attribute__((weak, alias("Default_Handler"), noreturn)) void name(void)

/* Core system exceptions. */
IRQ_WEAK_ALIAS(NMI_Handler);
IRQ_WEAK_ALIAS(HardFault_Handler);

/* STM32G0 peripheral IRQs (weak; overridden when drivers are added). */
IRQ_WEAK_ALIAS(WWDG_IRQHandler);
IRQ_WEAK_ALIAS(RTC_TAMP_IRQHandler);
IRQ_WEAK_ALIAS(FLASH_IRQHandler);
IRQ_WEAK_ALIAS(RCC_IRQHandler);
IRQ_WEAK_ALIAS(EXTI0_1_IRQHandler);
IRQ_WEAK_ALIAS(EXTI2_3_IRQHandler);
IRQ_WEAK_ALIAS(EXTI4_15_IRQHandler);
IRQ_WEAK_ALIAS(DMA1_Channel1_IRQHandler);
IRQ_WEAK_ALIAS(DMA1_Channel2_3_IRQHandler);
IRQ_WEAK_ALIAS(DMA1_Ch4_7_IRQHandler);
IRQ_WEAK_ALIAS(ADC1_IRQHandler);
IRQ_WEAK_ALIAS(TIM1_BRK_UP_TRG_COM_IRQHandler);
IRQ_WEAK_ALIAS(TIM1_CC_IRQHandler);
IRQ_WEAK_ALIAS(TIM3_IRQHandler);
IRQ_WEAK_ALIAS(TIM6_IRQHandler);
IRQ_WEAK_ALIAS(TIM14_IRQHandler);
IRQ_WEAK_ALIAS(TIM15_IRQHandler);
IRQ_WEAK_ALIAS(TIM16_IRQHandler);
IRQ_WEAK_ALIAS(TIM17_IRQHandler);
IRQ_WEAK_ALIAS(I2C1_IRQHandler);
IRQ_WEAK_ALIAS(I2C2_IRQHandler);
IRQ_WEAK_ALIAS(SPI1_IRQHandler);
IRQ_WEAK_ALIAS(SPI2_IRQHandler);
IRQ_WEAK_ALIAS(USART1_IRQHandler);
IRQ_WEAK_ALIAS(USART2_IRQHandler);

/**
 * @brief Cortex-M0+ exception vector table, placed in the @c .isr_vector section.
 */
__attribute__((section(".isr_vector"), used))
void (*const g_pfnVectors[])(void) = {
    (void (*)(void))(&_estack),
    Reset_Handler,
    NMI_Handler,
    HardFault_Handler,
    0, 0, 0, 0, 0, 0, 0,          /* 4..10 reserved */
    SVC_Handler,
    0, 0,                           /* 12..13 reserved */
    PendSV_Handler,
    SysTick_Handler,
    WWDG_IRQHandler,
    RTC_TAMP_IRQHandler,
    FLASH_IRQHandler,
    RCC_IRQHandler,
    EXTI0_1_IRQHandler,
    EXTI2_3_IRQHandler,
    EXTI4_15_IRQHandler,
    0,
    DMA1_Channel1_IRQHandler,
    DMA1_Channel2_3_IRQHandler,
    DMA1_Ch4_7_IRQHandler,
    ADC1_IRQHandler,
    TIM1_BRK_UP_TRG_COM_IRQHandler,
    TIM1_CC_IRQHandler,
    0,
    TIM3_IRQHandler,
    TIM6_IRQHandler,
    0,
    TIM14_IRQHandler,
    TIM15_IRQHandler,
    TIM16_IRQHandler,
    TIM17_IRQHandler,
    I2C1_IRQHandler,
    I2C2_IRQHandler,
    SPI1_IRQHandler,
    SPI2_IRQHandler,
    USART1_IRQHandler,
    USART2_IRQHandler,
    0, 0, 0, 0,
};

/** @brief Vector table offset register on Cortex-M0+. */
#define SCB_VTOR ((volatile uint32_t *)0xE000ED08UL)

/**
 * @brief Weak default system initialization; does nothing until the LL clock
 *        driver replaces it.
 */
__attribute__((weak)) void SystemInit(void)
{
}

/**
 * @brief Reset entry: install the vector table, copy .data, zero .bss, call
 *        SystemInit() and main().
 * @note Does not return.
 */
void Reset_Handler(void)
{
    unsigned long *src;
    unsigned long *dst;

    /* Relocate the vector table to the application flash origin. */
    *SCB_VTOR = (uint32_t)(uintptr_t)&g_pfnVectors;

    /* Copy initialized data from flash (LMA) to SRAM (VMA). */
    src = &_sidata;
    for (dst = &_sdata; dst < &_edata;) {
        *dst++ = *src++;
    }

    /* Zero the BSS. */
    for (dst = &_sbss; dst < &_ebss;) {
        *dst++ = 0;
    }

    SystemInit();
    main();

    for (;;) {
    }
}
