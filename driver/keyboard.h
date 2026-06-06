// =============================================================================
// driver/keyboard.h — PS/2 Keyboard Driver Interface
// =============================================================================
// The PS/2 keyboard controller communicates via port 0x60 (data) and 0x64
// (status/command).  Each keypress generates an IRQ1 with a scancode.
// We convert scancodes to ASCII characters using a lookup table.
// =============================================================================
#pragma once
#include "../kernel.h"

// Character callback type — called once per printable keypress
using KeyHandler = void (*)(char c);

// Initialise the keyboard driver and register the IRQ1 handler
void keyboard_init();

// Register a callback function to be called for each keypress
void keyboard_set_handler(KeyHandler handler);
