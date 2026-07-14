#pragma once
#include "kernel.h"

using InterruptHandler = void (*)(u32 irq_num);

void interrupt_init();
void irq_register_handler(u32 irq_num, InterruptHandler handler);
void irq_send_eoi(u32 irq_num);

extern u32 g_tick_count;

extern "C" void clint_timer_init();
extern "C" void handle_trap(u32 mcause, u32 mepc);
