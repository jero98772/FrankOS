#pragma once
#include "../kernel.h"

void fb_init(u32 bar0);
void fb_putc(char c);
void fb_puts(const char* s);
void fb_clear();
bool fb_is_active();
