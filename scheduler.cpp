#include "scheduler.h"
#include "interrupt.h"
#include "memory.h"
#include "proc.h"
#include "driver/screen.h"

extern "C" void context_switch_asm(CpuContext* from, CpuContext* to);
extern "C" void process_start_trampoline();

static CpuContext* shell_ctx = nullptr;
static CpuContext internal_sched_ctx = {};
static PCB* run_queue_head = nullptr;
static PCB* current_process = nullptr;

static PCB*  all_processes[MAX_PROCESSES];
static u32   process_count = 0;

static PCB   idle_pcb;
static u8    idle_stack[8192];

constexpr u32 DEFAULT_QUANTUM = 10;
constexpr u32 MIN_PRIORITY = 1;
constexpr u32 MAX_PRIORITY = 20;
constexpr u32 VRUNTIME_BASE = 1024;

static void idle_task() {
    for (;;) {
        asm volatile ("wfi");
    }
}

static void append_to_queue(PCB* p) {
    p->state = ProcessState::READY;
    p->next  = nullptr;

    if (!run_queue_head) {
        run_queue_head = p;
        p->next = p;
        return;
    }
    PCB* tail = run_queue_head;
    while (tail->next != run_queue_head) tail = tail->next;
    tail->next = p;
    p->next    = run_queue_head;
}

static void remove_from_queue(PCB* target) {
    if (!run_queue_head) return;

    if (run_queue_head == target && run_queue_head->next == run_queue_head) {
        run_queue_head = nullptr;
        return;
    }
    PCB* prev = run_queue_head;
    while (prev->next != target) {
        prev = prev->next;
        if (prev == run_queue_head) return;
    }
    prev->next = target->next;
    if (run_queue_head == target) run_queue_head = target->next;
    target->next = nullptr;
}

static PCB* pick_next() {
    if (!run_queue_head) return nullptr;

    /* EEVDF: pick READY process with smallest vruntime */
    PCB* best = nullptr;
    PCB* p = run_queue_head;
    do {
        if (p->state == ProcessState::READY && p->priority > 0) {
            if (!best || p->vruntime < best->vruntime)
                best = p;
        }
        p = p->next;
    } while (p != run_queue_head);

    /* Fall back to idle if nothing else is READY */
    if (!best && idle_pcb.state == ProcessState::READY)
        return &idle_pcb;

    return best;
}

static void timer_irq_handler(u32) {
    ++g_tick_count;
    if (current_process) {
        ++current_process->total_ticks;
        if (current_process->time_slice > 0)
            --current_process->time_slice;
        /* EEVDF: accumulate virtual runtime for current process */
        current_process->vruntime += VRUNTIME_BASE / priority_to_weight(current_process->priority);
    }
}

void scheduler_init() {
    process_count = 0;
    run_queue_head = nullptr;
    current_process = nullptr;

    /* Create idle process (priority 0 — always lowest) */
    memset(&idle_pcb, 0, sizeof(PCB));
    idle_pcb.pid = 0;
    for (int i = 0; i < 4; ++i) idle_pcb.name[i] = "idle"[i];
    idle_pcb.state = ProcessState::NEW;
    idle_pcb.stack = idle_stack;
    idle_pcb.stack_size = sizeof(idle_stack);
    idle_pcb.priority = 0;
    idle_pcb.time_slice = 1;

    u32 sp = (u32)(idle_stack + sizeof(idle_stack));
    sp -= 4; *((u32*)sp) = (u32)process_exit;
    sp -= 4; *((u32*)sp) = (u32)idle_task;
    memset(&idle_pcb.context, 0, sizeof(CpuContext));
    idle_pcb.context.ra = (u32)process_start_trampoline;
    idle_pcb.context.sp = sp;
    register u32 current_gp asm("gp");
    idle_pcb.context.gp = current_gp;
    append_to_queue(&idle_pcb);

    irq_register_handler(0, timer_irq_handler);
}

void scheduler_add_process(PCB* pcb) {
    if (!pcb) return;
    if (process_count < MAX_PROCESSES)
        all_processes[process_count++] = pcb;
    append_to_queue(pcb);
    proc_create_entry(pcb);
}

void scheduler_register_shell(CpuContext* ctx) {
    shell_ctx = ctx;
}

void scheduler_timer_tick() {
    for (u32 i = 0; i < process_count; ++i) {
        PCB* p = all_processes[i];
        if (p->state == ProcessState::BLOCKED && p->sleep_ticks > 0) {
            if (--p->sleep_ticks == 0)
                p->state = ProcessState::READY;
        }
    }
}

/* Called from handle_trap after timer interrupt processing.
   Preempts the current process when its quantum expires or when a
   higher-priority process becomes ready. */
void scheduler_check_preempt() {
    if (current_process == &idle_pcb) {
        PCB* next = pick_next();
        if (next && next != &idle_pcb) {
            next->state = ProcessState::RUNNING;
            PCB* old = current_process;
            current_process = next;
            context_switch_asm(&old->context, &next->context);
        }
        return;
    }

    if (!current_process) return;

    bool should_preempt = (current_process->time_slice == 0);
    if (!should_preempt) {
        PCB* hp = pick_next();
        if (hp && hp != current_process && hp != &idle_pcb
            && hp->priority > current_process->priority)
            should_preempt = true;
    }
    if (!should_preempt) return;

    current_process->time_slice = DEFAULT_QUANTUM;
    current_process->state = ProcessState::READY;

    PCB* next = pick_next();
    if (next && next != current_process) {
        next->state = ProcessState::RUNNING;
        PCB* old = current_process;
        current_process = next;
        context_switch_asm(&old->context, &next->context);
    } else {
        current_process->state = ProcessState::RUNNING;
    }
}

void scheduler_tick() {
    /* Clean up exited processes */
    for (u32 i = 0; i < process_count; ) {
        if (all_processes[i]->state == ProcessState::EXIT) {
            PCB* dead = all_processes[i];
            remove_from_queue(dead);
            for (u32 j = i; j < process_count - 1; ++j)
                all_processes[j] = all_processes[j + 1];
            --process_count;
            process_destroy(dead);
        } else {
            ++i;
        }
    }

    /* If nothing is running, start a READY user process (priority > 0).
       The main loop IS our idle — never context-switch to idle here or
       the shell (keyboard poll) never runs again. */
    if (!current_process || current_process == &idle_pcb) {
        PCB* next = pick_next();
        if (next && next->priority > 0 && next != current_process) {
            CpuContext* save_ctx = shell_ctx ? shell_ctx : &internal_sched_ctx;
            next->state = ProcessState::RUNNING;
            PCB* old = current_process;
            current_process = next;
            context_switch_asm(save_ctx, &next->context);
            if (!old) current_process = nullptr;
        }
    }
}

void scheduler_yield() {
    if (!current_process || current_process == &idle_pcb)
        return;

    current_process->time_slice = DEFAULT_QUANTUM;
    current_process->state = ProcessState::READY;

    PCB* to = pick_next();
    if (to && to != &idle_pcb && to != current_process) {
        to->state = ProcessState::RUNNING;
        PCB* old = current_process;
        current_process = to;
        context_switch_asm(&old->context, &to->context);
    } else if (shell_ctx) {
        PCB* old = current_process;
        current_process = nullptr;
        context_switch_asm(&old->context, shell_ctx);
    } else {
        current_process->state = ProcessState::RUNNING;
    }
}

void scheduler_sleep(u32 ticks) {
    if (!current_process || current_process == &idle_pcb)
        return;

    current_process->state = ProcessState::BLOCKED;
    current_process->sleep_ticks = ticks;
    current_process->time_slice = DEFAULT_QUANTUM;

    PCB* to = pick_next();
    if (to && to != &idle_pcb && to != current_process) {
        to->state = ProcessState::RUNNING;
        PCB* old = current_process;
        current_process = to;
        context_switch_asm(&old->context, &to->context);
    } else if (shell_ctx) {
        PCB* old = current_process;
        current_process = nullptr;
        context_switch_asm(&old->context, shell_ctx);
    } else {
        kernel_panic("scheduler_sleep: no next process and no shell_ctx");
    }
}

bool scheduler_set_priority(u32 pid, u32 priority) {
    if (priority < MIN_PRIORITY) priority = MIN_PRIORITY;
    if (priority > MAX_PRIORITY) priority = MAX_PRIORITY;
    for (u32 i = 0; i < process_count; ++i) {
        if (all_processes[i]->pid == pid) {
            all_processes[i]->priority = priority;
            return true;
        }
    }
    return false;
}

void scheduler_exit_current() {
    if (!current_process || current_process == &idle_pcb)
        return;

    ProcessState old_state = current_process->state;
    current_process->state = ProcessState::ZOMBIE;
    remove_from_queue(current_process);
    proc_update_state(current_process, old_state);

    PCB* next = pick_next();
    if (next && next != &idle_pcb) {
        next->state = ProcessState::RUNNING;
        PCB* dead = current_process;
        current_process = next;
        context_switch_asm(&dead->context, &next->context);
    } else if (shell_ctx) {
        PCB* dead = current_process;
        current_process = nullptr;
        context_switch_asm(&dead->context, shell_ctx);
    } else {
        kernel_panic("scheduler_exit_current: no next process and no shell_ctx");
    }
}

bool scheduler_kill(u32 pid) {
    for (u32 i = 0; i < process_count; ++i) {
        if (all_processes[i]->pid == pid) {
            proc_remove_entry(all_processes[i]);
            remove_from_queue(all_processes[i]);
            all_processes[i]->state = ProcessState::EXIT;
            return true;
        }
    }
    return false;
}

void scheduler_list_processes() {
    screen_puts(" PID  STATE    PRI  TICKS   NAME\n");
    screen_puts("----  -------  ---  ------  ----\n");
    for (u32 i = 0; i < process_count; ++i)
        process_print(all_processes[i]);
    if (process_count == 0)
        screen_puts("  (no user processes)\n");
}


