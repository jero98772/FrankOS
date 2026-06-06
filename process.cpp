// =============================================================================
// process.cpp — Process Creation, Destruction, and PCB Management
// =============================================================================
// process_create() sets up a new PCB so it is ready to be scheduled:
//   1. Allocates a PCB struct and a private stack from the kernel heap
//   2. Initialises the saved CPU context so that when the scheduler does
//      its first "context switch" to this process, execution begins at
//      entry_fn() with a clean stack
//   3. Returns the PCB in state NEW — it is NOT added to the run queue here;
//      the caller (or the shell 'spawn' command) adds it via scheduler_add_process()
// =============================================================================

#include "process.h"
#include "memory.h"
#include "scheduler.h"
#include "driver/screen.h"

// ─── PID counter ──────────────────────────────────────────────────────────────
static u32 next_pid = 1;

// ─── process_create ───────────────────────────────────────────────────────────
PCB* process_create(const char* name, void (*entry_fn)()) {
    // Allocate the PCB itself
    PCB* pcb = (PCB*)kmalloc(sizeof(PCB));
    if (!pcb) return nullptr;
    memset(pcb, 0, sizeof(PCB));

    // Allocate a private kernel stack for this process
    u8* stack = (u8*)kmalloc(PROCESS_STACK_SIZE);
    if (!stack) {
        kfree(pcb);
        return nullptr;
    }
    memset(stack, 0, PROCESS_STACK_SIZE);

    // ── Fill in the PCB ──────────────────────────────────────────────────────
    pcb->pid        = next_pid++;
    pcb->state      = ProcessState::NEW;
    pcb->stack      = stack;
    pcb->stack_size = PROCESS_STACK_SIZE;
    pcb->next       = nullptr;
    pcb->time_slice = 10;           // Default quantum: 10 timer ticks
    pcb->total_ticks = 0;

    // Copy name (up to 31 chars + null)
    int i = 0;
    while (name[i] && i < 31) { pcb->name[i] = name[i]; ++i; }
    pcb->name[i] = 0;

    // ── Set up the initial CPU context ───────────────────────────────────────
    // We want execution to start at entry_fn when this process first runs.
    // The context will be "restored" by the scheduler's context_switch routine.
    //
    // Stack layout we set up:
    //   [stack_top - 4]  return address → process_exit (so returning from
    //                    entry_fn automatically calls process_exit)
    //   [stack_top - 8]  (first local variable slot)
    //
    // EIP is set to entry_fn so the first "resume" jumps there.
    // ESP points to the return address slot.

    u32 stack_top = (u32)(stack + PROCESS_STACK_SIZE);

    // Place process_exit as the return address at the top of the stack
    // so that if the entry function ever returns, we clean up gracefully.
    stack_top -= 4;
    *((u32*)stack_top) = (u32)process_exit;

    // Initialise all registers to sane defaults
    memset(&pcb->context, 0, sizeof(CpuContext));
    pcb->context.eip    = (u32)entry_fn;
    pcb->context.esp    = stack_top;
    pcb->context.ebp    = stack_top;
    // EFLAGS: bit 1 is always 1; bit 9 is IF (Interrupt Enable)
    // We want the process to run with interrupts enabled.
    pcb->context.eflags = 0x202;

    return pcb;
}

// ─── process_exit ─────────────────────────────────────────────────────────────
// Called by a process (or placed as its return address) when it finishes.
// Marks the PCB as EXIT so the scheduler reaps it at the next tick.
void process_exit() {
    // The scheduler knows which process is running — mark it done.
    // scheduler_exit_current() does the actual state change and yields.
    scheduler_exit_current();
    // This function should never return (scheduler will not give us the CPU
    // again after marking us EXIT).  Hang just in case.
    for (;;) hlt();
}

// ─── process_destroy ──────────────────────────────────────────────────────────
// Free all resources held by a process.  Only call this after the process has
// reached the EXIT state (i.e., it is no longer on the run queue).
void process_destroy(PCB* pcb) {
    if (!pcb) return;
    kfree(pcb->stack);
    kfree(pcb);
}

// ─── process_print ────────────────────────────────────────────────────────────
// Print one summary line for the 'ps' command.
void process_print(const PCB* pcb) {
    char buf[12];

    // PID (right-aligned in 4 chars)
    u32 pid = pcb->pid;
    int pi = 3;
    buf[4] = ' ';
    buf[5] = 0;
    for (int k = 3; k >= 0; --k) {
        buf[k] = (pid > 0) ? ('0' + (pid % 10)) : ' ';
        pid /= 10;
    }
    screen_puts(buf);

    screen_puts("  ");
    screen_puts(process_state_name(pcb->state));
    screen_puts("  ");

    // Tick count
    u32 t = pcb->total_ticks;
    pi = 0;
    if (t == 0) { buf[pi++] = '0'; }
    else {
        char tmp[10]; int ti = 0;
        while (t > 0) { tmp[ti++] = '0' + (t % 10); t /= 10; }
        while (ti > 0) buf[pi++] = tmp[--ti];
    }
    buf[pi++] = 't'; buf[pi++] = 'k'; buf[pi] = 0;
    // Pad to 6 chars
    while (pi < 6) { buf[pi++] = ' '; buf[pi] = 0; }
    screen_puts(buf);
    screen_puts("  ");

    screen_puts(pcb->name);
    screen_putc('\n');
}
