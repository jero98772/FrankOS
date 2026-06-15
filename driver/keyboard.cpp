#include "keyboard.h"
#include "screen.h"
#include "../interrupt.h"

/* NS16550A UART (same as screen driver) */
constexpr u32  UART_BASE   = 0x10000000;
constexpr u32  UART_IER    = 0x01;

#define KEYBUF_SIZE 256

static KeyHandler      key_callback = nullptr;
static volatile char   keybuf[KEYBUF_SIZE];
static volatile u32    keybuf_head = 0;
static volatile u32    keybuf_tail = 0;

void keyboard_init() {
    key_callback = nullptr;
    keybuf_head = 0;
    keybuf_tail = 0;

    /* Enable UART received-data-available interrupt (IER bit 0) */
    volatile u8* uart = (volatile u8*)UART_BASE;
    uart[UART_IER] = 0x01;
}

void keyboard_set_handler(KeyHandler handler) {
    key_callback = handler;
}

/* Called from the external interrupt handler (handle_external_interrupt
   in interrupt.cpp).  Stores one character in the lock-free circular
   buffer.  Drops the character if the buffer is full. */
void keyboard_isr_putc(char c) {
    if (c == '\r') c = '\n';
    if (c == 127)  c = '\b';

    u32 next = (keybuf_head + 1) % KEYBUF_SIZE;
    if (next != keybuf_tail) {
        keybuf[keybuf_head] = c;
        keybuf_head = next;
    }
}

/* Drains the circular buffer and calls the key callback for each char.
   Called from the shell's main loop. */
void keyboard_poll() {
    if (!key_callback) return;

    while (keybuf_tail != keybuf_head) {
        char c = keybuf[keybuf_tail];
        keybuf_tail = (keybuf_tail + 1) % KEYBUF_SIZE;
        key_callback(c);
    }
}
