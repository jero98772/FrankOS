// =============================================================================
// process.h — Process Control Block (PCB) and Process Management Interface
// =============================================================================
// The PCB is the kernel's representation of a process. It holds everything
// the scheduler needs to suspend and resume a process, plus metadata like the
// process name, PID, and current state.
// =============================================================================
#pragma once
#include "kernel.h"

// ─── Process States ───────────────────────────────────────────────────────────
// State machine diagram:
//
//   [NEW] ──────────────────────────────────► [READY]
//                                               │   ▲
//                                  scheduler    │   │  preempted /
//                                  picks it     ▼   │  yields
//                                           [RUNNING]
//                                            │     │
//                               wait for     │     │  process calls
//                               event/IO     ▼     │  process_exit()
//                                        [BLOCKED]  │
//                                            │      ▼
//                               event        │   [EXIT]
//                               arrives      │      │
//                               (→READY)     │      └─── scheduler reaps it
//                               ◄────────────┘
//
// NEW      — PCB allocated and initialised, not yet in any run queue
// READY    — waiting on the run queue to be scheduled
// RUNNING  — currently executing on the CPU
// BLOCKED  — waiting for an event (I/O, sleep, semaphore)
// EXIT     — process has terminated; PCB waiting to be freed (zombie)

enum class ProcessState : u8 {
    NEW     = 0,
    READY   = 1,
    RUNNING = 2,
    BLOCKED = 3,
    EXIT    = 4,
};

// Human-readable names — used when printing the process table
constexpr const char* process_state_name(ProcessState s) {
    switch (s) {
        case ProcessState::NEW:     return "NEW    ";
        case ProcessState::READY:   return "READY  ";
        case ProcessState::RUNNING: return "RUNNING";
        case ProcessState::BLOCKED: return "BLOCKED";
        case ProcessState::EXIT:    return "EXIT   ";
        default:                    return "???????";
    }
}

// ─── Saved CPU registers ──────────────────────────────────────────────────────
// When a process is context-switched out, its register state is saved here so
// it can be restored exactly when it runs next.
// In a real OS this lives in a separate kernel stack; here we keep it simple.
struct CpuContext {
    u32 eax, ebx, ecx, edx;
    u32 esi, edi;
    u32 ebp, esp;
    u32 eip;        // Next instruction to execute when resumed
    u32 eflags;
};

// ─── Process stack size ───────────────────────────────────────────────────────
constexpr u32 PROCESS_STACK_SIZE = 4096;   // 4 KB per process stack

// ─── Process Control Block ────────────────────────────────────────────────────
// Maximum 32 processes in the system simultaneously (keeps things simple).
constexpr u32 MAX_PROCESSES = 32;

struct PCB {
    u32          pid;               // Unique process ID (1-based)
    char         name[32];          // Human-readable name (null-terminated)
    ProcessState state;             // Current state
    CpuContext   context;           // Saved register state
    u8*          stack;             // Pointer to base of this process's stack
    u32          stack_size;        // Stack size in bytes
    PCB*         next;              // Next PCB in scheduler run queue
    u32          time_slice;        // Timer ticks remaining in current quantum
    u32          total_ticks;       // Total timer ticks this process has run
};

// ─── Interface ────────────────────────────────────────────────────────────────

// Create a new process that will execute `entry_fn` when scheduled.
// Returns a pointer to the new PCB (state = NEW), or nullptr on failure.
PCB* process_create(const char* name, void (*entry_fn)());

// Mark the current process as EXIT.  Called from within the process itself.
void process_exit();

// Free a PCB and its stack.  Called by the scheduler after reaping EXIT procs.
void process_destroy(PCB* pcb);

// Print a one-line summary of a PCB (used by the 'ps' shell command)
void process_print(const PCB* pcb);
