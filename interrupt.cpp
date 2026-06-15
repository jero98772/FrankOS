#include "interrupt.h"
#include "scheduler.h"
#include "driver/screen.h"
#include "driver/keyboard.h"

/* CLINT memory-mapped registers (QEMU virt) */
constexpr u32 CLINT_BASE     = 0x02000000;
constexpr u32 CLINT_MTIMECMP = CLINT_BASE + 0x4000;
constexpr u32 CLINT_MTIME    = CLINT_BASE + 0xBFF8;

/* PLIC — Platform-Level Interrupt Controller (QEMU virt) */
constexpr u32 PLIC_BASE      = 0x0C000000;
constexpr u32 PLIC_PRIORITY  = PLIC_BASE + 0x000000;
constexpr u32 PLIC_ENABLE    = PLIC_BASE + 0x002000;
constexpr u32 PLIC_THRESHOLD = PLIC_BASE + 0x200000;
constexpr u32 PLIC_CLAIM     = PLIC_BASE + 0x200004;

/* UART IRQ number on QEMU RISC-V virt */
constexpr u32 UART_IRQ       = 10;

/* Timer frequency: QEMU virt runs at ~10 MHz */
constexpr u32 TIMER_FREQ     = 10000000;
constexpr u32 TIMER_INTERVAL = TIMER_FREQ / 100;

static InterruptHandler irq_handlers[16] = {};
u32 g_tick_count = 0;

extern "C" void clint_timer_init() {
    u32 mtime_low  = *(volatile u32*)CLINT_MTIME;
    u32 mtime_high = *(volatile u32*)(CLINT_MTIME + 4);
    u64 mtime = ((u64)mtime_high << 32) | mtime_low;
    u64 cmp   = mtime + TIMER_INTERVAL;
    *(volatile u32*)(CLINT_MTIMECMP + 4) = (u32)(cmp >> 32);
    *(volatile u32*)CLINT_MTIMECMP       = (u32)(cmp);
}

/* ─── External interrupt (PLIC) handler ──────────────────────────────────── */
/* Called from handle_trap for machine external interrupts (mcause 0x8000000B).
   Reads the claiming IRQ from the PLIC, dispatches it, then completes it. */

void handle_external_interrupt() {
    u32 irq = *(volatile u32*)PLIC_CLAIM;
    if (irq == 0) return;

    if (irq == UART_IRQ) {
        volatile u8* uart = (volatile u8*)0x10000000;
        while (*(volatile u8*)(uart + 5) & 1) {
            char c = (char)*(volatile u8*)(uart + 0);
            keyboard_isr_putc(c);
        }
    }

    *(volatile u32*)PLIC_CLAIM = irq;
}

/* ─── PLIC initialisation ───────────────────────────────────────────────── */

static void plic_init() {
    /* Set priority for UART IRQ (lowest non-zero = 1) */
    *(volatile u32*)(PLIC_PRIORITY + UART_IRQ * 4) = 1;

    /* Enable UART IRQ for context 0 (machine mode) */
    volatile u32* enable = (volatile u32*)PLIC_ENABLE;
    enable[0] |= (1 << UART_IRQ);

    /* Set threshold to 0 (accept all interrupts with priority > 0) */
    *(volatile u32*)PLIC_THRESHOLD = 0;
}

extern "C" void handle_trap(u32 mcause, u32) {
    if (mcause == 0x80000007) {
        u32 mtime_low  = *(volatile u32*)CLINT_MTIME;
        u32 mtime_high = *(volatile u32*)(CLINT_MTIME + 4);
        u64 mtime = ((u64)mtime_high << 32) | mtime_low;
        u64 cmp = mtime + TIMER_INTERVAL;
        *(volatile u32*)(CLINT_MTIMECMP + 4) = (u32)(cmp >> 32);
        *(volatile u32*)CLINT_MTIMECMP       = (u32)(cmp);

        if (irq_handlers[0])
            irq_handlers[0](0);

        scheduler_timer_tick();
        scheduler_check_preempt();
    } else if (mcause == 0x8000000B) {
        handle_external_interrupt();
    }
}

void irq_register_handler(u32 irq_num, InterruptHandler handler) {
    if (irq_num < 16)
        irq_handlers[irq_num] = handler;
}

void interrupt_init() {
    for (int i = 0; i < 16; ++i)
        irq_handlers[i] = nullptr;

    plic_init();
}
