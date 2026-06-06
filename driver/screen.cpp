// =============================================================================
// driver/screen.cpp — VGA 80×25 Text-Mode Driver
// =============================================================================
// The VGA hardware text buffer is a 2-byte-per-cell array at 0xB8000.
// We maintain a software cursor (col, row) and scroll the buffer upward
// when we reach the bottom row.
//
// The VGA CRTC (Cathode Ray Tube Controller) is programmed via port I/O to
// move the blinking hardware cursor to match the software position.
// =============================================================================

#include "screen.h"

// ─── Constants ────────────────────────────────────────────────────────────────
constexpr u32  VGA_WIDTH    = 80;
constexpr u32  VGA_HEIGHT   = 25;
constexpr u32  VGA_BUFFER   = 0xB8000;  // Physical address of VGA text buffer

// VGA CRTC index/data ports (for hardware cursor control)
constexpr u16  VGA_CRTC_INDEX = 0x3D4;
constexpr u16  VGA_CRTC_DATA  = 0x3D5;
constexpr u8   CRTC_CURSOR_HI = 0x0E;
constexpr u8   CRTC_CURSOR_LO = 0x0F;

// ─── State ────────────────────────────────────────────────────────────────────
static volatile u16* vga_buf = (volatile u16*)VGA_BUFFER;
static u32  cursor_col  = 0;
static u32  cursor_row  = 0;
static u8   text_color  = 0;    // Packed [bg(4)][fg(4)]

// ─── make_entry: pack character + attribute into a VGA cell ──────────────────
static u16 make_entry(char c, u8 color) {
    return (u16)(u8)c | ((u16)color << 8);
}

// ─── update_hw_cursor: move the blinking hardware cursor ─────────────────────
static void update_hw_cursor() {
    u32 pos = cursor_row * VGA_WIDTH + cursor_col;
    outb(VGA_CRTC_INDEX, CRTC_CURSOR_HI);
    outb(VGA_CRTC_DATA,  (u8)((pos >> 8) & 0xFF));
    outb(VGA_CRTC_INDEX, CRTC_CURSOR_LO);
    outb(VGA_CRTC_DATA,  (u8)(pos & 0xFF));
}

// ─── scroll: move all lines up by one, blank the bottom row ──────────────────
static void scroll() {
    // Move rows 1..24 to rows 0..23
    for (u32 row = 0; row < VGA_HEIGHT - 1; ++row)
        for (u32 col = 0; col < VGA_WIDTH; ++col)
            vga_buf[row * VGA_WIDTH + col] =
                vga_buf[(row + 1) * VGA_WIDTH + col];

    // Blank the last row
    u16 blank = make_entry(' ', text_color);
    for (u32 col = 0; col < VGA_WIDTH; ++col)
        vga_buf[(VGA_HEIGHT - 1) * VGA_WIDTH + col] = blank;

    // Move cursor up one row (it was on VGA_HEIGHT, now on VGA_HEIGHT-1)
    if (cursor_row > 0) --cursor_row;
}

// ─── screen_init ──────────────────────────────────────────────────────────────
void screen_init() {
    // Default: light grey on black
    text_color  = (VGA_COLOR_BLACK << 4) | VGA_COLOR_LIGHT_GREY;
    cursor_col  = 0;
    cursor_row  = 0;
    screen_clear();
}

// ─── screen_clear ─────────────────────────────────────────────────────────────
void screen_clear() {
    u16 blank = make_entry(' ', text_color);
    for (u32 i = 0; i < VGA_WIDTH * VGA_HEIGHT; ++i)
        vga_buf[i] = blank;
    cursor_col = 0;
    cursor_row = 0;
    update_hw_cursor();
}

// ─── screen_set_color ─────────────────────────────────────────────────────────
void screen_set_color(VgaColor fg, VgaColor bg) {
    text_color = (u8)(((u8)bg << 4) | ((u8)fg & 0x0F));
}

// ─── screen_putc ──────────────────────────────────────────────────────────────
void screen_putc(char c) {
    if (c == '\n') {
        // Newline: move to start of next row
        cursor_col = 0;
        ++cursor_row;
    } else if (c == '\r') {
        cursor_col = 0;
    } else if (c == '\b') {
        // Backspace: move one cell left and blank it
        if (cursor_col > 0) {
            --cursor_col;
            vga_buf[cursor_row * VGA_WIDTH + cursor_col] = make_entry(' ', text_color);
        }
    } else if (c == '\t') {
        // Tab: advance to next 8-column boundary
        cursor_col = (cursor_col + 8) & ~7u;
        if (cursor_col >= VGA_WIDTH) {
            cursor_col = 0;
            ++cursor_row;
        }
    } else {
        // Normal printable character
        vga_buf[cursor_row * VGA_WIDTH + cursor_col] = make_entry(c, text_color);
        ++cursor_col;
        if (cursor_col >= VGA_WIDTH) {
            cursor_col = 0;
            ++cursor_row;
        }
    }

    // Scroll if we've gone past the last row
    if (cursor_row >= VGA_HEIGHT)
        scroll();

    update_hw_cursor();
}

// ─── screen_puts ──────────────────────────────────────────────────────────────
void screen_puts(const char* s) {
    while (*s) screen_putc(*s++);
}
