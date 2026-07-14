# kernel/process — Process Control Block

Process/thread abstraction: PCB, context, creation, destruction.

## Key Types
- `ProcessState` — enum: NEW, READY, RUNNING, BLOCKED, EXIT
- `CpuContext` — callee-saved RISC-V registers (ra, sp, gp, tp, s0–s11)
- `PCB` — PID, name, state, context, stack, priority, sleep_ticks, etc.

## Key Functions
- `process_create(name, entry_fn)` — allocate PCB + stack, init context
- `process_exit()` — mark current as EXIT, call scheduler_exit_current
- `process_destroy(pcb)` — free PCB and stack

## Assembly
- `context_switch_asm(from, to)` — in `boot/start.S`: save/restore callee regs
- `process_start_trampoline` — initial launch: call entry_fn, then process_exit

## Dependencies
- `kernel.h` (types, CpuContext)
- `memory.h` — kmalloc for PCB/stack
- `scheduler.h` — scheduler_exit_current
- drivers: screen (for debug)
