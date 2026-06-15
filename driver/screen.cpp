#include "screen.h"
#include "framebuffer.h"
#include "../pci.h"

/* NS16550A UART on QEMU virt at 0x10000000 */
constexpr u32  UART_BASE   = 0x10000000;

/* Register offsets (byte-aligned) */
constexpr u32  UART_THR    = 0x00;
constexpr u32  UART_LSR    = 0x05;
constexpr u32  UART_FCR    = 0x02;

/* LSR bit masks */
constexpr u8   LSR_THRE    = (1 << 5);

static u32 cursor_col = 0;
static u32 cursor_row = 0;
static u8   fg_color   = VGA_COLOR_LIGHT_GREY;
static u8   bg_color   = VGA_COLOR_BLACK;

/* Terminal busy flag + background output buffer */
static bool term_busy    = false;
static char term_buf[4096];
static u32  term_buf_len = 0;

/* Write directly to THR — on QEMU the UART is always ready. */
static void uart_putc(char c) {
    volatile u8* uart = (volatile u8*)UART_BASE;
    *(volatile u8*)(uart + UART_THR) = (u8)c;
}

void screen_init() {
    volatile u8* uart = (volatile u8*)UART_BASE;

    /* Enable FIFO (safe even if UART is already running) */
    uart[UART_FCR] = 0x01;

    fg_color  = VGA_COLOR_LIGHT_GREY;
    bg_color  = VGA_COLOR_BLACK;

    /* Try to find and init PCI display device for framebuffer output */
    u8 fb_bus, fb_dev;
    u32 fb_bar0;
    if (pci_find_display(&fb_bus, &fb_dev, &fb_bar0) == 0) {
        u32 cmd = pci_read32(fb_bus, fb_dev, 0, 0x04);
        cmd |= 0x06;
        pci_write32(fb_bus, fb_dev, 0, 0x04, cmd);
        fb_init(fb_bar0);
    }

    screen_clear();
}

void screen_clear() {
    uart_putc(27); uart_putc('['); uart_putc('2'); uart_putc('J');
    uart_putc(27); uart_putc('['); uart_putc('H');
    fb_clear();
}

/* VGA color index → ANSI color index (VGA order differs from ANSI) */
static const u8 vga_to_ansi[8] = {0, 4, 2, 6, 1, 5, 3, 7};

static void ansi_fg(u8 vga_color) {
    u8 idx = vga_to_ansi[vga_color & 7];
    if (vga_color < 8) {
        uart_putc('3');
    } else {
        uart_putc('9');
    }
    uart_putc('0' + idx);
}

static void ansi_bg(u8 vga_color) {
    u8 idx = vga_to_ansi[vga_color & 7];
    if (vga_color < 8) {
        uart_putc('4');
        uart_putc('0' + idx);
    } else {
        uart_putc('1');
        uart_putc('0');
        uart_putc('0' + idx);
    }
}

void screen_set_color(VgaColor fg, VgaColor bg) {
    fg_color = (u8)fg;
    bg_color = (u8)bg;

    uart_putc(27); uart_putc('['); uart_putc('0'); uart_putc(';');
    ansi_fg((u8)fg);
    uart_putc(';');
    ansi_bg((u8)bg);
    uart_putc('m');
}

void screen_putc(char c) {
    if (c == '\b') {
        uart_putc(8);
        uart_putc(' ');
        uart_putc(8);
        if (cursor_col > 0) --cursor_col;
    } else {
        uart_putc(c);
        if (c == '\n') {
            cursor_col = 0;
            ++cursor_row;
        } else {
            ++cursor_col;
            if (cursor_col >= 80) {
                cursor_col = 0;
                ++cursor_row;
            }
        }
    }
    fb_putc(c);
}

void screen_puts(const char* s) {
    while (*s) screen_putc(*s++);
}

/* ─── Terminal discipline ─────────────────────────────────────────────── */

void term_set_busy(bool busy) {
    term_busy = busy;
}

static void term_write_raw(const char* s, u32 len) {
    volatile u8* uart = (volatile u8*)UART_BASE;
    for (u32 i = 0; i < len; ++i)
        *(volatile u8*)(uart + UART_THR) = (u8)s[i];
}

void term_flush() {
    if (term_buf_len == 0) return;
    term_write_raw(term_buf, term_buf_len);
    term_buf_len = 0;
}

void bg_putc(char c) {
    if (!term_busy) {
        uart_putc(c);
        return;
    }
    if (term_buf_len < sizeof(term_buf) - 1)
        term_buf[term_buf_len++] = c;
}

void bg_puts(const char* s) {
    while (*s) bg_putc(*s++);
}
