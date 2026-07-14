# kernel/interrupt — Trap & Interrupt Handling

CLINT timer interrupt + trap dispatch.

## Key Functions
- `interrupt_init()` — set up CLINT timer compare
- `handle_trap(mcause, mepc)` — C trap handler (timer, software, external)
- `irq_register_handler(irq_num, handler)` — register external IRQ handler
- `clint_timer_init()` — asm-callable, sets initial mtimecmp

## Key Globals
- `g_tick_count` — incremented on each timer interrupt

## Dependencies
- `kernel.h` (types)
- `scheduler.h` — timer tick → scheduler_timer_tick + scheduler_tick
- drivers: screen (for debug prints)
