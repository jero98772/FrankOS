#include "framebuffer.h"
#include "font.h"
#include "../pci.h"

#define FB_WIDTH  640
#define FB_HEIGHT 480
#define FB_BPP    32
#define FB_PITCH  (FB_WIDTH * (FB_BPP / 8))

#define FB_COLS   (FB_WIDTH / FB_FONT_W)
#define FB_ROWS   (FB_HEIGHT / FB_FONT_H)

static volatile u32* fb = 0;
static u32 fb_pitch = FB_PITCH;
static u32 cur_row = 0, cur_col = 0;
static bool active = false;

static u32 fg_pixel = 0x00AAAAAA;
static u32 bg_pixel = 0x00000000;

static void draw_pixel(u32 x, u32 y, u32 color) {
    if (x >= FB_WIDTH || y >= FB_HEIGHT) return;
    fb[y * (fb_pitch / 4) + x] = color;
}

static void draw_char(u32 row, u32 col, char c) {
    u32 base_x = col * FB_FONT_W;
    u32 base_y = row * FB_FONT_H;

    int idx = (u8)c - 32;
    if (idx < 0 || idx >= 95) idx = 0;

    for (u32 fy = 0; fy < FB_FONT_H; ++fy) {
        u8 bits = font_8x8[idx][fy];
        for (u32 fx = 0; fx < FB_FONT_W; ++fx) {
            u32 color = (bits & (1 << (7 - fx))) ? fg_pixel : bg_pixel;
            draw_pixel(base_x + fx, base_y + fy, color);
        }
    }
}

void fb_init(u32 bar0) {
    u32 fb_addr = bar0 & ~0xF;
    if (fb_addr < 0x80000000) return;

    fb = (volatile u32*)fb_addr;
    active = true;

    u32* p = (u32*)fb;
    for (u32 i = 0; i < FB_WIDTH * FB_HEIGHT; ++i)
        p[i] = 0;
}

bool fb_is_active() { return active; }

void fb_clear() {
    if (!active) return;
    u32* p = (u32*)fb;
    for (u32 i = 0; i < FB_WIDTH * FB_HEIGHT; ++i)
        p[i] = bg_pixel;
    cur_row = 0;
    cur_col = 0;
}

static void fb_scroll() {
    if (!active) return;
    for (u32 row = 0; row < FB_ROWS - 1; ++row)
        for (u32 col = 0; col < FB_COLS; ++col)
            draw_char(row, col, ' ');
    cur_row = FB_ROWS - 1;
    cur_col = 0;
}

void fb_putc(char c) {
    if (!active) return;

    if (c == '\n') {
        cur_col = 0;
        ++cur_row;
    } else if (c == '\r') {
        cur_col = 0;
    } else if (c == '\b') {
        if (cur_col > 0) {
            --cur_col;
            draw_char(cur_row, cur_col, ' ');
        }
    } else {
        draw_char(cur_row, cur_col, c);
        ++cur_col;
        if (cur_col >= FB_COLS) {
            cur_col = 0;
            ++cur_row;
        }
    }

    if (cur_row >= FB_ROWS) fb_scroll();
}

void fb_puts(const char* s) {
    while (*s) fb_putc(*s++);
}
