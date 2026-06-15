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

// Register the shell/main-loop context so the scheduler can switch back to it.
void scheduler_register_shell(CpuContext* ctx);

// Put the current process to sleep for `ticks` timer ticks (BLOCKED state).
// The process is automatically woken up and set to READY when the time expires.
void scheduler_sleep(u32 ticks);

// Set a process's priority by PID (0=lowest, 255=highest). Returns false if not found.
bool scheduler_set_priority(u32 pid, u32 priority);

// Called from the timer IRQ handler — decrements sleep_ticks for BLOCKED processes,
// waking those whose sleep has expired.
void scheduler_timer_tick();

// Called from handle_trap (timer interrupt path). Preempts the current process
// if its quantum expired or a higher-priority process is ready.
void scheduler_check_preempt();
