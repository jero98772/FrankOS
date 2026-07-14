# kernel/scheduler — Round-Robin Scheduler

Preemptive, priority-aware round-robin scheduler.

## Key Functions
- `scheduler_init()` — create idle process, set up timer IRQ
- `scheduler_add_process(pcb)` — NEW → READY, add to ready queue
- `scheduler_tick()` — called from timer IRQ, decrements time slice
- `scheduler_yield()` — voluntarily yield CPU
- `scheduler_sleep(ticks)` — block for N timer ticks
- `scheduler_kill(pid)` — terminate process
- `scheduler_list_processes()` — print process table
- `scheduler_set_priority(pid, pri)` — adjust priority (1–20)
- `scheduler_timer_tick()` — wake up processes whose sleep expired

## Dependencies
- `process.h` — PCB, ProcessState, CpuContext
- `interrupt.h` — IRQ registration
- `memory.h` — kmalloc for PCB creation
- drivers: screen (for debug/ps output)
