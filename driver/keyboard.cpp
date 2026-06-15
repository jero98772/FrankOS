#include "keyboard.h"
#include "screen.h"
#include "../interrupt.h"

/* NS16550A UART (same as screen driver) */
constexpr u32  UART_BASE   = 0x10000000;
constexpr u32  UART_RBR    = 0x00;
constexpr u32  UART_LSR    = 0x05;
constexpr u8   LSR_DR      = (1 << 0);

static KeyHandler key_callback = nullptr;

void keyboard_init() {
    key_callback = nullptr;
}

void keyboard_set_handler(KeyHandler handler) {
    key_callback = handler;
}

void keyboard_poll() {
    if (!key_callback) return;

    volatile u8* uart = (volatile u8*)UART_BASE;
    while (*(volatile u8*)(uart + UART_LSR) & LSR_DR) {
        char c = (char)*(volatile u8*)(uart + UART_RBR);
        /* Convert carriage return to newline */
        if (c == '\r') c = '\n';
        if (c == 127) c = '\b';
        key_callback(c);
    }
}
