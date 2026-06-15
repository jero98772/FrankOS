#pragma once
#include "../kernel.h"

using KeyHandler = void (*)(char c);

void keyboard_init();
void keyboard_set_handler(KeyHandler handler);
void keyboard_poll();

/* Called from the UART interrupt handler (in interrupt.cpp) to buffer a char.
   Safe to call from ISR context — uses a lock-free circular buffer. */
void keyboard_isr_putc(char c);
