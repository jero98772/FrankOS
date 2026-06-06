// =============================================================================
// scheduler.cpp — Round-Robin Preemptive Scheduler
// =============================================================================
// This implements a simple round-robin scheduler using a circular linked list
// of PCBs in the READY state.
//
// Data structure:
//
//   run_queue_head ──► [shell] ──► [idle] ──► [demo_1] ──► ... ──► (wraps back)
//
// The currently running process is `current_process`.
// The run queue contains only READY processes.
//
// Context switching:
//   Because we do NOT have separate user/kernel modes in this tutorial OS,
//   context switching is done entirely in software by saving and restoring the
//   CpuContext structure.  A real OS would use the TSS and the CPU's hardware
//   task-switching mechanism, or a carefully written assembly trampoline.
//
// Timer IRQ:
//   The PIT (Programmable Interval Timer, IRQ0) is programmed to fire at
//   ~100 Hz (every 10 ms).  Each tick decrements the current process's
//   time_slice.  When it hits zero, scheduler_tick() picks the next READY
//   process and switches to it.
// =============================================================================

#include "scheduler.h"
#include "interrupt.h"
#include "memory.h"
#include "driver/screen.h"

// ─── PIT (timer) programming ──────────────────────────────────────────────────
// The 8253/8254 Programmable Interval Timer runs at a base frequency of
// 1,193,182 Hz.  To get ~100 Hz we divide by 11932.
constexpr u16 PIT_CMD   = 0x43;
constexpr u16 PIT_DATA0 = 0x40;
constexpr u32 PIT_FREQUENCY = 100;          // Target Hz
constexpr u32 PIT_DIVISOR   = 1193182 / PIT_FREQUENCY;  // ≈ 11932

static void pit_init() {
    // Mode 3 = Square Wave, channel 0, lobyte/hibyte access
    outb(PIT_CMD, 0x36);
    outb(PIT_DATA0, (u8)(PIT_DIVISOR & 0xFF));       // Low byte
    outb(PIT_DATA0, (u8)((PIT_DIVISOR >> 8) & 0xFF)); // High byte
}

// ─── Scheduler state ──────────────────────────────────────────────────────────
static PCB* run_queue_head = nullptr;   // First process in circular READY list
static PCB* current_process = nullptr;  // Currently running process

// All PCBs in the system (including BLOCKED and EXIT)
static PCB*  all_processes[MAX_PROCESSES];
static u32   process_count = 0;

constexpr u32 DEFAULT_QUANTUM = 10;    // 10 timer ticks = 100ms at 100 Hz

// ─── Run queue operations ─────────────────────────────────────────────────────
// append_to_queue: Add a PCB to the tail of the circular READY list.
static void append_to_queue(PCB* p) {
    p->state = ProcessState::READY;
    p->next  = nullptr;

    if (!run_queue_head) {
        run_queue_head = p;
        p->next = p;        // Circular: points to itself
        return;
    }
    // Find the tail (the node whose next == run_queue_head)
    PCB* tail = run_queue_head;
    while (tail->next != run_queue_head) tail = tail->next;
    tail->next = p;
    p->next    = run_queue_head;    // Close the circle
}

// remove_from_queue: Remove a specific PCB from the circular READY list.
static void remove_from_queue(PCB* target) {
    if (!run_queue_head) return;

    // Special case: only one element
    if (run_queue_head == target && run_queue_head->next == run_queue_head) {
        run_queue_head = nullptr;
        return;
    }
    // Find the node before target
    PCB* prev = run_queue_head;
    while (prev->next != target) {
        prev = prev->next;
        if (prev == run_queue_head) return;  // Not found
    }
    prev->next = target->next;
    if (run_queue_head == target) run_queue_head = target->next;
    target->next = nullptr;
}

// ─── Context switch ───────────────────────────────────────────────────────────
// Save current process's registers into its PCB, then restore the next
// process's registers from its PCB.
//
// IMPORTANT: In a real OS this is a carefully written assembly routine.
// Here we use inline assembly within a C++ function.  The key insight is:
//   - "Saving context" means capturing the values of all general-purpose
//     registers PLUS EIP and ESP at the point of the switch.
//   - "Restoring context" means loading those values back so execution
//     continues from where the other process left off.
//
// We fake EIP by using a label trick: after loading ESP from the next process,
// we set EIP to a "resume" label so the saved process will continue
// right after the switch when it is next scheduled.
static void context_switch(PCB* from, PCB* to) {
    if (from == to) return;

    // Mark state transitions
    if (from && from->state == ProcessState::RUNNING)
        from->state = ProcessState::READY;
    to->state = ProcessState::RUNNING;
    current_process = to;

    if (!from) {
        // First ever switch: just restore the new process's context
        // We do a simplified "longjmp" to the entry point
        u32 new_esp = to->context.esp;
        u32 new_eip = to->context.eip;
        asm volatile (
            "mov %0, %%esp\n"   // Load new stack pointer
            "jmp *%1\n"         // Jump to new process's EIP
            : : "r"(new_esp), "r"(new_eip) : "memory"
        );
        // Never returns
    }

    // Save current context and switch to next.
    // We save EIP by using a local label — when this process is resumed it
    // will continue from the "resume" label, which returns to the caller.
    asm volatile (
        // Save caller-saved registers into from->context
        "mov %%eax, %[eax]\n"
        "mov %%ebx, %[ebx]\n"
        "mov %%ecx, %[ecx]\n"
        "mov %%edx, %[edx]\n"
        "mov %%esi, %[esi]\n"
        "mov %%edi, %[edi]\n"
        "mov %%ebp, %[ebp]\n"
        "mov %%esp, %[esp]\n"
        "pushfl\n"
        "pop %[eflags]\n"
        // Set EIP of the saved process to the "resume" label below
        "movl $1f, %[eip]\n"
        // Restore next process's general-purpose registers
        "mov %[neax], %%eax\n"
        "mov %[nebx], %%ebx\n"
        "mov %[necx], %%ecx\n"
        "mov %[nedx], %%edx\n"
        "mov %[nesi], %%esi\n"
        "mov %[nedi], %%edi\n"
        "mov %[nebp], %%ebp\n"
        "mov %[nesp], %%esp\n"
        "push %[neflags]\n"
        "popfl\n"
        // Jump to next process's EIP
        "jmp *%[neip]\n"
        // ── Resume point: 'from' process continues here when rescheduled ──
        "1:\n"
        // Output operands — saved into from->context
        : [eax]    "=m"(from->context.eax),
          [ebx]    "=m"(from->context.ebx),
          [ecx]    "=m"(from->context.ecx),
          [edx]    "=m"(from->context.edx),
          [esi]    "=m"(from->context.esi),
          [edi]    "=m"(from->context.edi),
          [ebp]    "=m"(from->context.ebp),
          [esp]    "=m"(from->context.esp),
          [eip]    "=m"(from->context.eip),
          [eflags] "=m"(from->context.eflags)
        // Input operands — loaded from to->context
        : [neax]    "m"(to->context.eax),
          [nebx]    "m"(to->context.ebx),
          [necx]    "m"(to->context.ecx),
          [nedx]    "m"(to->context.edx),
          [nesi]    "m"(to->context.esi),
          [nedi]    "m"(to->context.edi),
          [nebp]    "m"(to->context.ebp),
          [nesp]    "m"(to->context.esp),
          [neip]    "m"(to->context.eip),
          [neflags] "m"(to->context.eflags)
        : "memory"
    );
    // 'from' process resumes here after being rescheduled (via the "1:" label)
}

// ─── pick_next ────────────────────────────────────────────────────────────────
// Choose the next READY process from the circular run queue.
// Simple round-robin: start from the node after current_process.
static PCB* pick_next() {
    if (!run_queue_head) return nullptr;

    // Start searching from the node after the current one
    PCB* start = current_process ? current_process->next : run_queue_head;
    if (!start) start = run_queue_head;

    PCB* p = start;
    do {
        if (p->state == ProcessState::READY) return p;
        p = p->next;
    } while (p != start);

    // No READY process found (only blocked/exit ones, or queue empty)
    return nullptr;
}

// ─── Timer IRQ handler ────────────────────────────────────────────────────────
// Fired by IRQ0 at ~100 Hz.  Increments the tick counter and triggers
// preemptive context switches when a process's quantum expires.
static void timer_irq_handler(u32) {
    ++g_tick_count;

    if (current_process) {
        ++current_process->total_ticks;

        if (current_process->time_slice > 0)
            --current_process->time_slice;

        if (current_process->time_slice == 0) {
            // Quantum expired — reset and let scheduler_tick() switch
            current_process->time_slice = DEFAULT_QUANTUM;
        }
    }
    irq_send_eoi(0);
}

// ─── scheduler_init ───────────────────────────────────────────────────────────
void scheduler_init() {
    process_count = 0;
    run_queue_head = nullptr;
    current_process = nullptr;

    // Program the PIT to fire at our desired frequency
    pit_init();

    // Register the timer IRQ handler
    irq_register_handler(0, timer_irq_handler);

    // Create the idle process — always READY, lowest priority
    // It runs when no other process is runnable.
    PCB* idle = process_create("idle", []() {
        for (;;) hlt();    // Idle: just halt waiting for interrupts
    });
    if (idle) {
        // Don't add idle to the global all_processes table —
        // manage it separately so it doesn't clutter 'ps' output
        append_to_queue(idle);
        idle->state = ProcessState::READY;
    }
}

// ─── scheduler_add_process ────────────────────────────────────────────────────
void scheduler_add_process(PCB* pcb) {
    if (!pcb) return;
    // Register in the global process table
    if (process_count < MAX_PROCESSES)
        all_processes[process_count++] = pcb;
    append_to_queue(pcb);
}

// ─── scheduler_tick ───────────────────────────────────────────────────────────
// Called from the kernel's main HLT loop. Checks for EXIT processes to reap
// and performs a context switch if the current quantum has expired.
void scheduler_tick() {
    // Reap any EXIT processes
    for (u32 i = 0; i < process_count; ) {
        if (all_processes[i]->state == ProcessState::EXIT) {
            PCB* dead = all_processes[i];
            remove_from_queue(dead);
            // Shift array
            for (u32 j = i; j < process_count - 1; ++j)
                all_processes[j] = all_processes[j + 1];
            --process_count;
            process_destroy(dead);
        } else {
            ++i;
        }
    }

    // If current process has used its quantum, pick the next one
    if (current_process && current_process->time_slice == 0) {
        current_process->time_slice = DEFAULT_QUANTUM;
        PCB* next = pick_next();
        if (next && next != current_process)
            context_switch(current_process, next);
    } else if (!current_process) {
        // Nothing running yet — start the first process
        PCB* next = pick_next();
        if (next) context_switch(nullptr, next);
    }
}

// ─── scheduler_yield ──────────────────────────────────────────────────────────
void scheduler_yield() {
    if (!current_process) return;
    current_process->time_slice = 0;   // Force quantum expiry
    PCB* next = pick_next();
    if (next && next != current_process)
        context_switch(current_process, next);
}

// ─── scheduler_exit_current ───────────────────────────────────────────────────
void scheduler_exit_current() {
    if (!current_process) return;
    current_process->state = ProcessState::EXIT;
    current_process->time_slice = 0;

    PCB* next = pick_next();
    if (next)
        context_switch(current_process, next);
}

// ─── scheduler_kill ───────────────────────────────────────────────────────────
bool scheduler_kill(u32 pid) {
    for (u32 i = 0; i < process_count; ++i) {
        if (all_processes[i]->pid == pid) {
            all_processes[i]->state = ProcessState::EXIT;
            return true;
        }
    }
    return false;
}

// ─── scheduler_list_processes ─────────────────────────────────────────────────
void scheduler_list_processes() {
    screen_puts(" PID  STATE    TICKS   NAME\n");
    screen_puts("----  -------  ------  ----\n");
    for (u32 i = 0; i < process_count; ++i)
        process_print(all_processes[i]);
    if (process_count == 0)
        screen_puts("  (no user processes)\n");
}

// ─── scheduler_current ────────────────────────────────────────────────────────
PCB* scheduler_current() {
    return current_process;
}