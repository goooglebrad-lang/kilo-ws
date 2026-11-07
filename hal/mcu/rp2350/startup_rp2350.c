/**
 * @file startup_rp2350.c
 * @brief Minimal RP2350 (Cortex-M33) startup for the CCU memory-feasibility
 *        skeleton.
 *
 * This is a link-only placeholder proving the RP2350 memory regions; the full
 * CCU build uses the Pico SDK boot stage 2 plus FreeRTOS (a later integration,
 * see the S02 evidence). The Cortex-M33 exception vector table differs from
 * Cortex-M0+ by the additional fault handlers at indices 4..6.
 */

#include <stdint.h>

extern unsigned long _estack;
extern unsigned long _sidata;
extern unsigned long _sdata;
extern unsigned long _edata;
extern unsigned long _sbss;
extern unsigned long _ebss;

extern int main(void);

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

IRQ_WEAK_ALIAS(NMI_Handler);
IRQ_WEAK_ALIAS(HardFault_Handler);
IRQ_WEAK_ALIAS(MemManage_Handler);
IRQ_WEAK_ALIAS(BusFault_Handler);
IRQ_WEAK_ALIAS(UsageFault_Handler);
IRQ_WEAK_ALIAS(SVC_Handler);
IRQ_WEAK_ALIAS(DebugMon_Handler);
IRQ_WEAK_ALIAS(PendSV_Handler);
IRQ_WEAK_ALIAS(SysTick_Handler);

/**
 * @brief Cortex-M33 exception vector table, placed in the @c .isr_vector section.
 */
__attribute__((section(".isr_vector"), used))
void (*const g_pfnVectors[])(void) = {
    (void (*)(void))(&_estack),
    Reset_Handler,
    NMI_Handler,
    HardFault_Handler,
    MemManage_Handler,
    BusFault_Handler,
    UsageFault_Handler,
    0, 0, 0, 0,                   /* 7..10 reserved (SecureFault when TZ enabled) */
    SVC_Handler,
    DebugMon_Handler,
    0,                            /* 13 reserved */
    PendSV_Handler,
    SysTick_Handler,
};

/** @brief Vector table offset register on Cortex-M33. */
#define SCB_VTOR ((volatile uint32_t *)0xE000ED08UL)

/**
 * @brief Reset entry: install the vector table, copy .data, zero .bss and call
 *        main().
 * @note Does not return.
 */
void Reset_Handler(void)
{
    unsigned long *src;
    unsigned long *dst;

    *SCB_VTOR = (uint32_t)(uintptr_t)&g_pfnVectors;

    src = &_sidata;
    for (dst = &_sdata; dst < &_edata;) {
        *dst++ = *src++;
    }

    for (dst = &_sbss; dst < &_ebss;) {
        *dst++ = 0;
    }

    main();

    for (;;) {
    }
}
