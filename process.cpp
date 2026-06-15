#include "process.h"
#include "memory.h"
#include "scheduler.h"
#include "driver/screen.h"

/* process_start_trampoline is defined in start.S */
extern "C" void process_start_trampoline();

static u32 next_pid = 1;

PCB* process_create(const char* name, void (*entry_fn)()) {
    PCB* pcb = (PCB*)kmalloc(sizeof(PCB));
    if (!pcb) return nullptr;
    memset(pcb, 0, sizeof(PCB));

    u8* stack = (u8*)kmalloc(PROCESS_STACK_SIZE);
    if (!stack) {
        kfree(pcb);
        return nullptr;
    }
    memset(stack, 0, PROCESS_STACK_SIZE);

    pcb->pid         = next_pid++;
    pcb->state       = ProcessState::NEW;
    pcb->stack       = stack;
    pcb->stack_size  = PROCESS_STACK_SIZE;
    pcb->next        = nullptr;
    pcb->time_slice  = 10;
    pcb->total_ticks = 0;
    pcb->priority    = 10;
    pcb->sleep_ticks = 0;
    pcb->vruntime = 0;

    int i = 0;
    while (name[i] && i < 31) { pcb->name[i] = name[i]; ++i; }
    pcb->name[i] = 0;

    /*
     * Stack layout for initial process launch:
     *
     *   High addr  ┌──────────────────────┐
     *              │    process_exit      │  ← return address for entry_fn
     *              ├──────────────────────┤
     *   sp  ──────►│      entry_fn        │  ← function to call
     *              └──────────────────────┘
     *   Low addr
     *
     * process_start_trampoline pops entry_fn, calls it (which sets ra as
     * the return address for entry_fn), then when entry_fn returns, it
     * jumps to process_exit.
     */
    u32 stack_top = (u32)(stack + PROCESS_STACK_SIZE);

    /* Push process_exit as the return address for entry_fn */
    stack_top -= 4;
    *((u32*)stack_top) = (u32)process_exit;

    /* Push entry_fn onto the stack */
    stack_top -= 4;
    *((u32*)stack_top) = (u32)entry_fn;

    /* Set context: ra = trampoline, sp = current stack top */
    memset(&pcb->context, 0, sizeof(CpuContext));
    pcb->context.ra = (u32)process_start_trampoline;
    pcb->context.sp = stack_top;
    /* gp MUST match the main kernel's gp, or gp-relative accesses will fault */
    register u32 current_gp asm("gp");
    pcb->context.gp = current_gp;

    return pcb;
}

void process_exit() {
    scheduler_exit_current();
    for (;;) wfi();
}

void process_destroy(PCB* pcb) {
    if (!pcb) return;
    kfree(pcb->stack);
    kfree(pcb);
}

static char* fmt_u32(u32 v, char* buf, int w) {
    char tmp[12];
    int ti = 0;
    if (v == 0) tmp[ti++] = '0';
    else { while (v > 0) { tmp[ti++] = '0' + (v % 10); v /= 10; } }
    int bi = 0;
    while (ti < w) { buf[bi++] = ' '; --ti; }
    while (ti > 0) buf[bi++] = tmp[--ti];
    buf[bi] = 0;
    return buf;
}

void process_print(const PCB* pcb) {
    char buf[16];
    fmt_u32(pcb->pid, buf, 4);
    screen_puts(buf);
    screen_puts("  ");
    screen_puts(process_state_name(pcb->state));
    screen_puts("  ");
    fmt_u32(pcb->priority, buf, 3);
    screen_puts(buf);
    screen_puts("  ");
    fmt_u32(pcb->total_ticks, buf, 6);
    screen_puts(buf);
    screen_puts("  ");
    screen_puts(pcb->name);
    screen_putc('\n');
}
