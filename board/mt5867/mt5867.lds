OUTPUT_FORMAT("elf32-littlearm", "elf32-littlearm", "elf32-littlearm")
OUTPUT_ARCH(arm)
ENTRY(_start)

MEMORY
{
    MBOOT_RAM (rwx) : ORIGIN = 0x27400000, LENGTH = 0x02400000
}

SECTIONS
{
    . = 0x27400000;

    .text : ALIGN(4)
    {
        KEEP(*(.vectors))
        *(.text*)
        *(.rodata*)
    } > MBOOT_RAM

    .data : ALIGN(4)
    {
        *(.data*)
    } > MBOOT_RAM

    __image_end = .;

    .bss (NOLOAD) : ALIGN(16384)
    {
        __bss_start = .;
        *(.bss*)
        *(COMMON)
        . = ALIGN(16);
        __bss_end = .;
    } > MBOOT_RAM

    .heap (NOLOAD) : ALIGN(16)
    {
        __heap_start = .;
        . += 0x00100000;
        __heap_end = .;
    } > MBOOT_RAM

    /DISCARD/ :
    {
        *(.comment)
        *(.note*)
        *(.ARM.exidx*)
    }
}
