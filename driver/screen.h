// =============================================================================
// driver/screen.h — VGA Text-Mode Screen Driver Interface
// =============================================================================
// The VGA text-mode framebuffer lives at physical address 0xB8000.
// It provides an 80×25 grid of cells; each cell is 2 bytes:
//   byte 0: ASCII character code
//   byte 1: attribute byte  [bg(4)] [fg(4)]  — 16 foreground + 16 background colors
// =============================================================================
#pragma once
#include "../kernel.h"

// ─── VGA color codes ─────────────────────────────────────────────────────────
enum VgaColor : u8 {
    VGA_COLOR_BLACK         = 0,
    VGA_COLOR_BLUE          = 1,
    VGA_COLOR_GREEN         = 2,
    VGA_COLOR_CYAN          = 3,
    VGA_COLOR_RED           = 4,
    VGA_COLOR_MAGENTA       = 5,
    VGA_COLOR_BROWN         = 6,
    VGA_COLOR_LIGHT_GREY    = 7,
    VGA_COLOR_DARK_GREY     = 8,
    VGA_COLOR_LIGHT_BLUE    = 9,
    VGA_COLOR_LIGHT_GREEN   = 10,
    VGA_COLOR_LIGHT_CYAN    = 11,
    VGA_COLOR_LIGHT_RED     = 12,
    VGA_COLOR_LIGHT_MAGENTA = 13,
    VGA_COLOR_LIGHT_BROWN   = 14,   // Often appears yellow
    VGA_COLOR_WHITE         = 15,
};

// Initialise the screen driver (clears the screen)
void screen_init();

// Print a single character to the current cursor position
void screen_putc(char c);

// Print a null-terminated string
void screen_puts(const char* s);

// Clear the entire screen
void screen_clear();

// Set the foreground and background color for subsequent output
void screen_set_color(VgaColor fg, VgaColor bg);

// ─── Terminal discipline for background-vs-foreground output ────────────
// When the shell is accepting keyboard input (term_busy = true), background
// process output via bg_putc/bg_puts is buffered instead of printed directly,
// so it doesn't garble the command line the user is typing.
// The shell calls term_set_busy(true) after printing the prompt,
// term_set_busy(false) when Enter is pressed, and term_flush() before
// printing the next prompt to drain any buffered background output.

// Write a character from a background process (may be buffered)
void bg_putc(char c);

// Write a string from a background process (may be buffered)
void bg_puts(const char* s);

// Flush any buffered output to the UART immediately
void term_flush();

// Set the terminal busy flag (true = background output is buffered)
void term_set_busy(bool busy);
