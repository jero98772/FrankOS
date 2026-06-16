#pragma once

#include "../../kernel.h"

void py_service_init();
void py_service_run_string(const char* source);
void py_service_run_file(const char* path);
void py_service_repl();
bool py_service_is_active();
void py_service_keyboard_handler(char c);
void py_service_end_repl();
