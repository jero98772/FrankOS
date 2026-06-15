.section .text.init
.global _start
_start:
    /* Early UART signal: write '.' to confirm boot starts */
    li   t0, 0x10000000
    li   t1, 0x2E          /* '.' */
    sb   t1, 0(t0)

    /* Zero out BSS */
    la   a0, __bss_start
    la   a1, __bss_end
1:  sw   zero, 0(a0)
    addi a0, a0, 4
    blt  a0, a1, 1b

    /* Zero out SBSS */
    la   a0, __sbss_start
    la   a1, __sbss_end
2:  sw   zero, 0(a0)
    addi a0, a0, 4
    blt  a0, a1, 2b

    /* Set stack pointer (16 KB stack at __stack_top) */
    la   sp, __stack_top

    /* Set global pointer for gp-relative data accesses */
    la   gp, __global_pointer$

    /* Set trap vector to our handler */
    la   t0, trap_vector
    csrw mtvec, t0

    /* Enable machine interrupts: timer (bit 7) + external (bit 11) */
    li   t0, 0x880
    csrw mie, t0

    /* Set initial mtimecmp for first timer interrupt */
    call clint_timer_init

    /* Jump to the C++ kernel */
    call kernel_main

    /* If kernel_main returns, hang forever */
3:  wfi
    j   3b

/* =========================================================================
 * trap_vector — Machine-mode trap handler
 *
 * Saves caller-saved registers on the current stack, calls the C handler
 * based on mcause, then restores and returns via mret.
 * ========================================================================= */
.align 4
.global trap_vector
trap_vector:
    /* Save caller-saved registers + mepc */
    addi sp, sp, -17*4
    sw   ra,  0*4(sp)
    sw   t0,  1*4(sp)
    sw   t1,  2*4(sp)
    sw   t2,  3*4(sp)
    sw   a0,  4*4(sp)
    sw   a1,  5*4(sp)
    sw   a2,  6*4(sp)
    sw   a3,  7*4(sp)
    sw   a4,  8*4(sp)
    sw   a5,  9*4(sp)
    sw   a6, 10*4(sp)
    sw   a7, 11*4(sp)
    sw   t3, 12*4(sp)
    sw   t4, 13*4(sp)
    sw   t5, 14*4(sp)
    sw   t6, 15*4(sp)

    csrr t0, mepc
    sw   t0, 16*4(sp)          /* save mepc on stack */

    csrr a0, mcause
    mv   a1, t0                /* a1 = mepc */
    call handle_trap

    /* Restore mepc before other regs */
    lw   t0, 16*4(sp)          /* restore mepc */
    csrw mepc, t0

    /* Restore caller-saved registers */
    lw   ra,  0*4(sp)
    lw   t0,  1*4(sp)
    lw   t1,  2*4(sp)
    lw   t2,  3*4(sp)
    lw   a0,  4*4(sp)
    lw   a1,  5*4(sp)
    lw   a2,  6*4(sp)
    lw   a3,  7*4(sp)
    lw   a4,  8*4(sp)
    lw   a5,  9*4(sp)
    lw   a6, 10*4(sp)
    lw   a7, 11*4(sp)
    lw   t3, 12*4(sp)
    lw   t4, 13*4(sp)
    lw   t5, 14*4(sp)
    lw   t6, 15*4(sp)
    addi sp, sp, 17*4

    mret

/* =========================================================================
 * context_switch_asm — Save current process registers, restore next
 *
 *  a0 = from (CpuContext*)
 *  a1 = to   (CpuContext*)
 *
 * Saves/restores only callee-saved registers + ra/sp/gp/tp.
 * The first time a process runs, ra points to process_start_trampoline.
 * ========================================================================= */
.global context_switch_asm
context_switch_asm:
    beqz a0, .Lload

    /* Save callee-saved registers to from->context */
    sw   ra, 0(a0)     /* context.ra  */
    sw   sp, 4(a0)     /* context.sp  */
    sw   gp, 8(a0)     /* context.gp  */
    sw   tp, 12(a0)    /* context.tp  */
    sw   s0, 16(a0)    /* context.s0  */
    sw   s1, 20(a0)    /* context.s1  */
    sw   s2, 24(a0)
    sw   s3, 28(a0)
    sw   s4, 32(a0)
    sw   s5, 36(a0)
    sw   s6, 40(a0)
    sw   s7, 44(a0)
    sw   s8, 48(a0)
    sw   s9, 52(a0)
    sw   s10, 56(a0)
    sw   s11, 60(a0)

.Lload:
    /* Restore callee-saved registers from to->context */
    lw   ra, 0(a1)     /* context.ra  */
    lw   sp, 4(a1)     /* context.sp  */
    lw   gp, 8(a1)     /* context.gp  */
    lw   tp, 12(a1)    /* context.tp  */
    lw   s0, 16(a1)    /* context.s0  */
    lw   s1, 20(a1)    /* context.s1  */
    lw   s2, 24(a1)
    lw   s3, 28(a1)
    lw   s4, 32(a1)
    lw   s5, 36(a1)
    lw   s6, 40(a1)
    lw   s7, 44(a1)
    lw   s8, 48(a1)
    lw   s9, 52(a1)
    lw   s10, 56(a1)
    lw   s11, 60(a1)

    /* Enable machine interrupts (MIE bit in mstatus) so the target
       process receives timer interrupts even when switched to from
       the trap handler (where MIE is automatically cleared). */
    li   t0, 8
    csrrs x0, mstatus, t0

    ret    /* Jump to restored ra */

/* =========================================================================
 * process_start_trampoline — Called when a process runs for the first time
 *
 * The initial stack is laid out as:
 *   [sp+0] = entry_fn
 *   [sp+4] = process_exit
 *
 * We pop entry_fn, call it (setting ra as the return address for entry_fn),
 * then when it returns we jump to process_exit.
 * ========================================================================= */
.global process_start_trampoline
process_start_trampoline:
    lw   t0, 0(sp)     /* t0 = entry_fn */
    addi sp, sp, 4     /* pop entry_fn */
    jalr ra, t0, 0     /* call entry_fn (sets ra to return address) */
    lw   t0, 0(sp)     /* t0 = process_exit */
    addi sp, sp, 4     /* pop process_exit */
    jr   t0            /* jump to process_exit */

/* =========================================================================
 * Stack space (16 KB in .bss)
 * ========================================================================= */
.section .bss
.align 16
__stack_bottom:
    .skip 16384
__stack_top:
