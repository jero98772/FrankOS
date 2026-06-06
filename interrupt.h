// =============================================================================
// interrupt.h — IDT, Exception, and IRQ Interface
// =============================================================================
#pragma once
#include "kernel.h"

// Handler function type — called when an interrupt fires.
// The `irq_num` parameter holds the IRQ line number (0–15) for hardware
// interrupts, or the exception number (0–31) for CPU exceptions.
using InterruptHandler = void (*)(u32 irq_num);

// Initialise the IDT and remap the PIC so hardware IRQs don't conflict with
// CPU exception vectors.  Enables the timer (IRQ0) and keyboard (IRQ1).
void interrupt_init();

// Register a C++ callback for a given IRQ line (0–15).
// Only one handler per IRQ is supported in this simple kernel.
void irq_register_handler(u32 irq_num, InterruptHandler handler);

// Send the End-Of-Interrupt signal to the PIC so it will fire further IRQs.
// Must be called at the end of every IRQ handler.
void irq_send_eoi(u32 irq_num);

// Number of timer ticks since boot (incremented by the timer IRQ handler)
extern u32 g_tick_count;
