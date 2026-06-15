#pragma once
#include "../kernel.h"

using KeyHandler = void (*)(char c);

void keyboard_init();
void keyboard_set_handler(KeyHandler handler);
void keyboard_poll();
