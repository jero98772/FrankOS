// =============================================================================
// scheduler.h — Round-Robin Scheduler Interface
// =============================================================================
#pragma once
#include "process.h"

// Initialise the scheduler: creates the idle process and sets up the timer IRQ.
void scheduler_init();

// Add a process to the ready queue (transitions NEW → READY).
void scheduler_add_process(PCB* pcb);

// Called from the timer IRQ (or from kernel_main's HLT loop).
// Decrements the running process's time slice; switches processes if expired.
void scheduler_tick();

// The running process voluntarily gives up the CPU (RUNNING → READY).
void scheduler_yield();

// Mark the current process as EXIT and yield immediately.
// Called by process_exit().
void scheduler_exit_current();

// Kill a process by PID. Returns true if found and terminated.
bool scheduler_kill(u32 pid);

// Print the process table (for the 'ps' shell command).
void scheduler_list_processes();

// Return a pointer to the currently running PCB (may be nullptr at very early boot)
PCB* scheduler_current();
