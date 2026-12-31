    .syntax unified
    .arch armv7-a
    .arm

    .section .vectors, "ax"
    .global _start
_start:
    b       reset
    ldr     pc, _undefined_instruction
    ldr     pc, _software_interrupt
    ldr     pc, _prefetch_abort
    ldr     pc, _data_abort
    ldr     pc, _not_used
    ldr     pc, _irq
    ldr     pc, _fiq

_undefined_instruction: .word hang_handler
_software_interrupt:    .word hang_handler
_prefetch_abort:        .word hang_handler
_data_abort:            .word hang_handler
_not_used:              .word hang_handler
_irq:                   .word hang_handler
_fiq:                   .word hang_handler

    .word   0x12345678

    .global _TEXT_BASE
_TEXT_BASE:
    .word   0x27400000
    .global _SYS_SDRAM_BASE
_SYS_SDRAM_BASE:
    .word   0x20000000
    .global _bss_start_ofs
_bss_start_ofs:
    .word   __bss_start - _start
    .global _bss_end_ofs
_bss_end_ofs:
    .word   __bss_end - _start
    .global _end_ofs
_end_ofs:
    .word   __image_end - _start

    .text
    .global reset
reset:
    ldr     sp, .L_init_sp
    mrs     r0, cpsr
    bic     r0, r0, #0x1f
    orr     r0, r0, #0xd3               /* SVC, IRQ/FIQ masked */
    msr     cpsr_cf, r0

    bl      cpu_init_cp15
    bl      mt5867_gic_init

    bic     sp, sp, #7

    ldr     r0, =__bss_start
    ldr     r1, =__bss_end
    mov     r2, #0
1:
    cmp     r0, r1
    bhs     2f
    str     r2, [r0], #4
    b       1b
2:
    mov     r0, #0
    bl      mt5867_board_init_f

hang_handler:
    wfi
    b       hang_handler

    .global set_irq_stack
set_irq_stack:
    mrs     r1, cpsr
    bic     r1, r1, #0x1f
    orr     r1, r1, #0xd2               /* IRQ mode */
    msr     cpsr_cf, r1
    mov     sp, r0
    mrs     r1, cpsr
    bic     r1, r1, #0x1f
    orr     r1, r1, #0xd3               /* SVC mode */
    msr     cpsr_cf, r1
    bx      lr

    .global cpu_init_cp15
cpu_init_cp15:
    mov     r0, #0
    mcr     p15, 0, r0, c8, c7, 0       /* TLBIALL */
    mcr     p15, 0, r0, c7, c5, 0       /* ICIALLU */

    mrc     p15, 0, r0, c1, c0, 0
    bic     r0, r0, #0x2000             /* V */
    bic     r0, r0, #0x0007             /* C, A, M */
    bic     r0, r0, #0x0002
    orr     r0, r0, #0x0800             /* Z */

    mrc     p15, 0, r1, c0, c1, 7       /* ID_PFR1 */
    and     r1, r1, #0x000f0000
    cmp     r1, #0
    orrne   r0, r0, #0x00800000

    mcr     p15, 0, r0, c1, c0, 0
    isb     sy
    bx      lr

    .global dcache_invalidate_enable
dcache_invalidate_enable:
    mrc     p15, 1, r3, c0, c0, 0       /* CCSIDR */
    mov     r1, #0x200
    sub     r1, r1, #1
    and     r3, r1, r3, lsr #13         /* num sets - 1 */
    mov     r0, #0
1:
    mov     r1, #0
2:
    lsl     r2, r0, #30                 /* way */
    orr     r2, r2, r1, lsl #5          /* set */
    mcr     p15, 0, r2, c7, c6, 2       /* DCISW */
    add     r1, r1, #1
    cmp     r1, r3
    ble     2b
    add     r0, r0, #1
    cmp     r0, #4
    blt     1b

    mrc     p15, 0, r0, c1, c0, 0
    orr     r0, r0, #0x0004             /* C */
    mcr     p15, 0, r0, c1, c0, 0
    mrc     p15, 0, r0, c1, c0, 0
    orr     r0, r0, #0x0800             /* Z */
    mcr     p15, 0, r0, c1, c0, 0
    mrc     p15, 0, r0, c1, c0, 1       /* ACTLR */
    orr     r0, r0, #0x0004
    mcr     p15, 0, r0, c1, c0, 1
    isb     sy
    bx      lr

    .global cpu_read_midr
cpu_read_midr:
    mrc     p15, 0, r0, c0, c0, 0
    bx      lr

    .global cpu_read_mpidr
cpu_read_mpidr:
    mrc     p15, 0, r0, c0, c0, 5
    bx      lr

    .global cpu_read_sctlr
cpu_read_sctlr:
    mrc     p15, 0, r0, c1, c0, 0
    bx      lr

    .global cpu_read_cpsr
cpu_read_cpsr:
    mrs     r0, cpsr
    bx      lr

    .balign 4
.L_init_sp:
    .word   0x29700780
