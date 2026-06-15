#pragma once
#include "kernel.h"

enum class ProcessState : u8 {
    NEW     = 0,
    READY   = 1,
    RUNNING = 2,
    BLOCKED = 3,
    EXIT    = 4,
    ZOMBIE  = 5,
};

constexpr const char* process_state_name(ProcessState s) {
    switch (s) {
        case ProcessState::NEW:     return "NEW    ";
        case ProcessState::READY:   return "READY  ";
        case ProcessState::RUNNING: return "RUNNING";
        case ProcessState::BLOCKED: return "BLOCKED";
        case ProcessState::EXIT:    return "EXIT   ";
        case ProcessState::ZOMBIE:  return "ZOMBIE ";
        default:                    return "???????";
    }
}

/* RISC-V callee-saved register context (saved by context_switch_asm) */
struct CpuContext {
    u32 ra;         /* x1: return address */
    u32 sp;         /* x2: stack pointer */
    u32 gp;         /* x3: global pointer */
    u32 tp;         /* x4: thread pointer */
    u32 s0;         /* x8: saved register / frame pointer */
    u32 s1;         /* x9: saved register */
    u32 s2;         /* x18 */
    u32 s3;         /* x19 */
    u32 s4;         /* x20 */
    u32 s5;         /* x21 */
    u32 s6;         /* x22 */
    u32 s7;         /* x23 */
    u32 s8;         /* x24 */
    u32 s9;         /* x25 */
    u32 s10;        /* x26 */
    u32 s11;        /* x27 */
};

/* EEVDF weight: higher priority = higher weight = more CPU share */
constexpr u32 priority_to_weight(u32 prio) {
    return prio ? prio : 1;
}

constexpr u32 PROCESS_STACK_SIZE = 8192;
constexpr u32 MAX_PROCESSES = 32;

struct PCB {
    u32          pid;
    char         name[32];
    ProcessState state;
    CpuContext   context;
    u8*          stack;
    u32          stack_size;
    PCB*         next;
    u32          time_slice;
    u32          total_ticks;
    u32          priority;     // higher = gets CPU more often (default 10)
    u32          vruntime;     // virtual runtime for EEVDF (fixed-point)
    u32          sleep_ticks;  // for BLOCKED: how many ticks left to sleep
};

PCB* process_create(const char* name, void (*entry_fn)());
void process_exit();
void process_destroy(PCB* pcb);
void process_print(const PCB* pcb);
