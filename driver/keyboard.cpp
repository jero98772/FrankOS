// =============================================================================
// driver/keyboard.cpp — PS/2 Keyboard Driver
// =============================================================================
// The keyboard controller sends an 8-bit scancode to I/O port 0x60 whenever
// a key is pressed (make code) or released (break code = make code | 0x80).
//
// We use the "Set 1" US QWERTY scancode set, which is the default on PC BIOS.
//
// Flow:
//   1. IRQ1 fires → irq_handler_common() in interrupt.cpp calls our handler
//   2. Our handler reads the scancode from port 0x60
//   3. Checks if it's a make or break code (bit 7 = 1 means key release)
//   4. If make code, looks up the ASCII character (handling Shift/Caps)
//   5. Calls the registered KeyHandler callback
// =============================================================================

#include "keyboard.h"
#include "screen.h"
#include "../interrupt.h"

// ─── I/O ports ────────────────────────────────────────────────────────────────
constexpr u16 KB_DATA_PORT   = 0x60;    // Read scancode / write command
constexpr u16 KB_STATUS_PORT = 0x64;    // Read: status,  Write: command

// ─── Scancode → ASCII lookup tables ──────────────────────────────────────────
// Index = scancode; value = ASCII character (0 = non-printable / handle specially)
// US QWERTY layout, Set 1 scancodes
static const char scancode_normal[128] = {
    0,    27,  '1', '2', '3', '4', '5', '6', '7', '8', '9',  '0', '-',  '=',  '\b', // 0x00-0x0E
    '\t', 'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p',  '[', ']', '\n',        // 0x0F-0x1C
    0,                                                                                  // 0x1D  Left Ctrl
    'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`',                    // 0x1E-0x29
    0,                                                                                  // 0x2A  Left Shift
    '\\', 'z', 'x', 'c', 'v', 'b', 'n', 'm', ',', '.', '/',                          // 0x2B-0x35
    0,                                                                                  // 0x36  Right Shift
    '*',
    0,    // Alt
    ' ',  // Space
    0,    // Caps Lock
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, // F1-F10
    0,    // Num Lock
    0,    // Scroll Lock
    '7', '8', '9', '-', '4', '5', '6', '+', '1', '2', '3', '0', '.', // Numpad
    0, 0, 0,
    0, 0  // F11, F12
};

static const char scancode_shifted[128] = {
    0,    27,  '!', '@', '#', '$', '%', '^', '&', '*', '(',  ')', '_',  '+',  '\b',
    '\t', 'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P',  '{', '}', '\n',
    0,    // Ctrl
    'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L', ':', '"', '~',
    0,    // Left Shift
    '|',  'Z', 'X', 'C', 'V', 'B', 'N', 'M', '<', '>', '?',
    0,    // Right Shift
    '*',
    0,    ' ',
    0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0,
    '7', '8', '9', '-', '4', '5', '6', '+', '1', '2', '3', '0', '.',
    0, 0, 0, 0, 0
};

// ─── Driver state ─────────────────────────────────────────────────────────────
static bool       shift_pressed = false;
static bool       caps_lock     = false;
static KeyHandler key_callback  = nullptr;

// ─── keyboard_irq_handler ─────────────────────────────────────────────────────
// Called by the IRQ dispatch for IRQ1 (keyboard).
static void keyboard_irq_handler(u32) {
    // Read the scancode from the keyboard data port
    u8 scancode = inb(KB_DATA_PORT);

    // Bit 7 set → key release (break code)
    bool released = (scancode & 0x80) != 0;
    u8   code     = scancode & 0x7F;    // Strip the release bit

    // Track modifier key states
    if (code == 0x2A || code == 0x36) { // Left Shift / Right Shift
        shift_pressed = !released;
        irq_send_eoi(1);
        return;
    }
    if (code == 0x3A && !released) {    // Caps Lock (toggle on press)
        caps_lock = !caps_lock;
        irq_send_eoi(1);
        return;
    }
    // Ignore all other key releases
    if (released) {
        irq_send_eoi(1);
        return;
    }

    // Translate scancode to ASCII
    char c = 0;
    if (code < 128) {
        if (shift_pressed)
            c = scancode_shifted[code];
        else
            c = scancode_normal[code];

        // Apply Caps Lock — only affects alphabetic characters
        if (caps_lock && c >= 'a' && c <= 'z') c -= 32;
        if (caps_lock && c >= 'A' && c <= 'Z') c += 32;
    }

    // Deliver the character to the registered callback
    if (c && key_callback)
        key_callback(c);

    irq_send_eoi(1);
}

// ─── keyboard_init ────────────────────────────────────────────────────────────
void keyboard_init() {
    shift_pressed = false;
    caps_lock     = false;
    key_callback  = nullptr;

    // Register our handler for IRQ1 (keyboard)
    irq_register_handler(1, keyboard_irq_handler);
}

// ─── keyboard_set_handler ─────────────────────────────────────────────────────
void keyboard_set_handler(KeyHandler handler) {
    key_callback = handler;
}
