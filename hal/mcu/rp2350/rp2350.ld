/* Linker script for the RP2350 CCU memory-feasibility skeleton.
 *
 * The RP2350 on the Pico 2 W runs application code from XIP external flash at
 * 0x10000000 (4 MiB, provisional per plan section 4.4) and has 520 KiB SRAM
 * (banked; a flat 512 KiB view is used here for the skeleton). The full CCU
 * build uses the Pico SDK's memmap_default.ld instead.
 */

ENTRY(Reset_Handler)

MEMORY
{
    FLASH (rx)  : ORIGIN = 0x10000000, LENGTH = 0x400000
    RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 0x80000
}

_estack = ORIGIN(RAM) + LENGTH(RAM);

SECTIONS
{
    .isr_vector :
    {
        . = ALIGN(4);
        KEEP(*(.isr_vector))
        . = ALIGN(4);
    } >FLASH

    .text :
    {
        . = ALIGN(4);
        *(.text)
        *(.text*)
        *(.rodata)
        *(.rodata*)
        . = ALIGN(4);
        _etext = .;
    } >FLASH

    _sidata = LOADADDR(.data);

    .data :
    {
        . = ALIGN(4);
        _sdata = .;
        *(.data)
        *(.data*)
        . = ALIGN(4);
        _edata = .;
    } >RAM AT> FLASH

    .bss :
    {
        . = ALIGN(4);
        _sbss = .;
        *(.bss)
        *(.bss*)
        *(COMMON)
        . = ALIGN(4);
        _ebss = .;
    } >RAM

    /DISCARD/ :
    {
        *(.ARM.attributes)
    }
}
