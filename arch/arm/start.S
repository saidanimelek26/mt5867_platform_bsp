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

_undefined_instruction: .word vec_undef
_software_interrupt:    .word vec_swi
_prefetch_abort:        .word vec_pabt
_data_abort:            .word vec_dabt
_not_used:              .word vec_unused
_irq:                   .word vec_irq
_fiq:                   .word vec_fiq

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

.macro EXC_STUB name, id
\name:
    ldr     sp, .L_exc_sp
    sub     sp, sp, #72
    stmia   sp, {r0-r12}
    str     sp, [sp, #52]
    str     lr, [sp, #56]
    mov     r2, pc
    str     r2, [sp, #60]
    mrs     r2, cpsr
    str     r2, [sp, #64]
    mrs     r2, spsr
    str     r2, [sp, #68]
    mov     r0, #\id
    mov     r1, sp
    bl      mt5867_exception_dump
1:
    wfi
    b       1b
.endm

    EXC_STUB vec_undef,  0
    EXC_STUB vec_swi,    1
    EXC_STUB vec_pabt,   2
    EXC_STUB vec_dabt,   3
    EXC_STUB vec_unused, 4
    EXC_STUB vec_irq,    5
    EXC_STUB vec_fiq,    6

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
    push    {lr}
    mrc     p15, 0, r0, c1, c0, 0
    tst     r0, #0x0004                 /* flush dirty lines if D-cache was on */
    blne    v7_flush_dcache_all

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
    ldr     r0, =_start
    mcr     p15, 0, r0, c12, c0, 0      /* VBAR = _start */
    isb     sy
    pop     {pc}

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

    .global dcache_clean_range
dcache_clean_range:
    mrc     p15, 1, r3, c0, c0, 0
    and     r3, r3, #7
    mov     r2, #16
    lsl     r2, r2, r3
    sub     r3, r2, #1
    bic     r0, r0, r3
1:
    mcr     p15, 0, r0, c7, c14, 1      /* DCCIMVAC */
    add     r0, r0, r2
    cmp     r0, r1
    blo     1b
    dsb     sy
    bx      lr

    .global dcache_inv_range
dcache_inv_range:
    mrc     p15, 1, r3, c0, c0, 0
    and     r3, r3, #7
    mov     r2, #16
    lsl     r2, r2, r3
    sub     r3, r2, #1
    tst     r0, r3
    bic     r0, r0, r3
    mcrne   p15, 0, r0, c7, c14, 1
1:
    mcr     p15, 0, r0, c7, c6, 1       /* DCIMVAC */
    add     r0, r0, r2
    cmp     r0, r1
    blo     1b
    dsb     sy
    bx      lr

    .global mmu_enable_l1
mmu_enable_l1:
    mov     r1, #0x3f                   /* domains 0..2 manager */
    mcr     p15, 0, r1, c3, c0, 0       /* DACR */
    mcr     p15, 0, r0, c2, c0, 0       /* TTBR0 */
    mrc     p15, 0, r1, c1, c0, 0
    orr     r1, r1, #0x1000             /* I */
    orr     r1, r1, #0x0001             /* M */
    mcr     p15, 0, r1, c1, c0, 0
    isb     sy
    bx      lr

    .global v7_flush_dcache_all
v7_flush_dcache_all:
    push    {r4-r11, lr}
    dmb     sy
    mrc     p15, 1, r0, c0, c0, 1       /* CLIDR */
    ands    r3, r0, #0x07000000
    lsr     r3, r3, #23                 /* LoC * 2 */
    beq     5f
    mov     r10, #0
1:
    add     r2, r10, r10, lsr #1
    lsr     r1, r0, r2
    and     r1, r1, #7
    cmp     r1, #2
    blt     4f
    mcr     p15, 2, r10, c0, c0, 0      /* CSSELR */
    isb     sy
    mrc     p15, 1, r1, c0, c0, 0       /* CCSIDR */
    and     r2, r1, #7
    add     r2, r2, #4
    movw    r4, #0x03ff
    ands    r4, r4, r1, lsr #3
    clz     r5, r4
    movw    r7, #0x7fff
    ands    r7, r7, r1, lsr #13
2:
    mov     r9, r4
3:
    orr     r11, r10, r9, lsl r5
    orr     r11, r11, r7, lsl r2
    mcr     p15, 0, r11, c7, c14, 2     /* DCCISW */
    subs    r9, r9, #1
    bge     3b
    subs    r7, r7, #1
    bge     2b
4:
    add     r10, r10, #2
    cmp     r3, r10
    bgt     1b
5:
    mov     r10, #0
    mcr     p15, 2, r10, c0, c0, 0
    dsb     sy
    isb     sy
    mov     r0, #0
    mcr     p15, 0, r0, c7, c5, 0       /* ICIALLU */
    pop     {r4-r11, pc}

    .global cpu_disable_caches_mmu
cpu_disable_caches_mmu:
    cpsid   aif
    mrc     p15, 0, r0, c1, c0, 0
    bic     r0, r0, #0x1000             /* I */
    bic     r0, r0, #0x0005             /* C | M */
    mcr     p15, 0, r0, c1, c0, 0
    isb     sy
    mov     r0, #0
    mcr     p15, 0, r0, c7, c5, 0       /* ICIALLU */
    mcr     p15, 0, r0, c7, c5, 6       /* BPIALL */
    mcr     p15, 0, r0, c8, c7, 0       /* TLBIALL */
    dsb     sy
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

    .global cpu_read_dfsr
cpu_read_dfsr:
    mrc     p15, 0, r0, c5, c0, 0
    bx      lr

    .global cpu_read_dfar
cpu_read_dfar:
    mrc     p15, 0, r0, c6, c0, 0
    bx      lr

    .global cpu_read_ifsr
cpu_read_ifsr:
    mrc     p15, 0, r0, c5, c0, 1
    bx      lr

    .global cpu_read_ifar
cpu_read_ifar:
    mrc     p15, 0, r0, c6, c0, 2
    bx      lr

    .global cpu_read_cpsr
cpu_read_cpsr:
    mrs     r0, cpsr
    bx      lr

    .arch_extension sec
    .global psci_smc_call
psci_smc_call:
    smc     #0
    bx      lr

    .global __aeabi_uidiv
    .global __aeabi_uidivmod
__aeabi_uidiv:
__aeabi_uidivmod:
    cmp     r1, #0
    bxeq    lr
    mov     r2, #0
    mov     r3, #0
    mov     ip, #32
1:
    lsl     r2, r2, #1
    adds    r0, r0, r0
    adcs    r3, r3, r3
    bcs     2f
    cmp     r3, r1
    blo     3f
2:
    sub     r3, r3, r1
    add     r2, r2, #1
3:
    subs    ip, ip, #1
    bne     1b
    mov     r0, r2
    mov     r1, r3
    bx      lr

    .balign 4
.L_init_sp:
    .word   0x29700780
.L_exc_sp:
    .word   0x296e0780
