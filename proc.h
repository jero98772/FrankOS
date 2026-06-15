#pragma once
#include "process.h"

void proc_init();
void proc_create_entry(PCB* pcb);
void proc_remove_entry(PCB* pcb);
void proc_update_state(PCB* pcb, ProcessState old_state);
void proc_list_processes();
