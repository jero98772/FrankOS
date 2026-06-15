#include "interrupt.h"
#include "scheduler.h"
#include "driver/screen.h"

/* CLINT memory-mapped registers (QEMU virt) */
constexpr u32 CLINT_BASE     = 0x02000000;
constexpr u32 CLINT_MSIP     = CLINT_BASE + 0x0000;
constexpr u32 CLINT_MTIMECMP = CLINT_BASE + 0x4000;
constexpr u32 CLINT_MTIME    = CLINT_BASE + 0xBFF8;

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
    /* Write mtimecmp: high word first, then low word (CLINT protocol) */
    *(volatile u32*)(CLINT_MTIMECMP + 4) = (u32)(cmp >> 32);
    *(volatile u32*)CLINT_MTIMECMP       = (u32)(cmp);
}

extern "C" void handle_trap(u32 mcause, u32 mepc) {
    (void)mepc;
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
    }
}

void irq_register_handler(u32 irq_num, InterruptHandler handler) {
    if (irq_num < 16)
        irq_handlers[irq_num] = handler;
}

void irq_send_eoi(u32 irq_num) {
    (void)irq_num;
}

void interrupt_init() {
    for (int i = 0; i < 16; ++i)
        irq_handlers[i] = nullptr;

    /* The trap vector is already set in start.S and MTIE is already enabled */
    /* timer_irq_handler is registered by scheduler_init() */
}


