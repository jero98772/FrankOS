#include "scheduler.h"
#include "interrupt.h"
#include "memory.h"
#include "driver/screen.h"

/* context_switch_asm is defined in start.S */
extern "C" void context_switch_asm(CpuContext* from, CpuContext* to);

static CpuContext* shell_ctx = nullptr;
static CpuContext internal_sched_ctx = {};
static PCB* run_queue_head = nullptr;
static PCB* current_process = nullptr;

static PCB*  all_processes[MAX_PROCESSES];
static u32   process_count = 0;

constexpr u32 DEFAULT_QUANTUM = 10;
constexpr u32 DEFAULT_PRIORITY = 10;
constexpr u32 MIN_PRIORITY = 1;
constexpr u32 MAX_PRIORITY = 20;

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

static void context_switch(CpuContext* from_ctx, PCB* to) {
    if (from_ctx == &to->context) return;

    to->state = ProcessState::RUNNING;
    current_process = to;

    context_switch_asm(from_ctx, &to->context);
}

static PCB* pick_next() {
    if (!run_queue_head) return nullptr;

    /* First pass: find the highest priority among READY processes */
    u32 best_priority = 0;
    PCB* p = run_queue_head;
    do {
        if (p->state == ProcessState::READY && p->priority > best_priority)
            best_priority = p->priority;
        p = p->next;
    } while (p != run_queue_head);

    if (best_priority == 0) return nullptr;

    /* Second pass: round-robin within that priority, starting after current */
    PCB* start = current_process ? current_process->next : run_queue_head;
    if (!start) start = run_queue_head;

    p = start;
    do {
        if (p->state == ProcessState::READY
            && p->priority == best_priority
            && p != current_process)
            return p;
        p = p->next;
    } while (p != start);

    /* Only the current process has this priority — return it if still READY */
    if (current_process
        && current_process->state == ProcessState::READY
        && current_process->priority == best_priority)
        return current_process;

    return nullptr;
}

static void timer_irq_handler(u32) {
    ++g_tick_count;

    if (current_process) {
        ++current_process->total_ticks;
        if (current_process->time_slice > 0)
            --current_process->time_slice;
    }
}

void scheduler_init() {
    process_count = 0;
    run_queue_head = nullptr;
    current_process = nullptr;

    irq_register_handler(0, timer_irq_handler);
}

void scheduler_add_process(PCB* pcb) {
    if (!pcb) return;
    if (process_count < MAX_PROCESSES)
        all_processes[process_count++] = pcb;
    append_to_queue(pcb);
}

void scheduler_register_shell(CpuContext* ctx) {
    shell_ctx = ctx;
}

void scheduler_timer_tick() {
    /* Called from timer IRQ handler — wake up sleeping processes */
    for (u32 i = 0; i < process_count; ++i) {
        PCB* p = all_processes[i];
        if (p->state == ProcessState::BLOCKED && p->sleep_ticks > 0) {
            if (--p->sleep_ticks == 0)
                p->state = ProcessState::READY;
        }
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

    /* Preempt current process if its quantum expired or a higher-priority process is ready */
    if (current_process) {
        PCB* hp = pick_next();
        bool should_preempt = (current_process->time_slice == 0);
        if (!should_preempt && hp && hp->priority > current_process->priority)
            should_preempt = true;

        if (should_preempt) {
            current_process->time_slice = DEFAULT_QUANTUM;
            current_process->state = ProcessState::READY;
            PCB* next = hp ? hp : pick_next();
            if (next) {
                context_switch(&current_process->context, next);
            }
        }
    }

    /* No process running — pick one if available */
    if (!current_process) {
        PCB* next = pick_next();
        if (next) {
            CpuContext* save_ctx = shell_ctx ? shell_ctx : &internal_sched_ctx;
            context_switch(save_ctx, next);
            current_process = nullptr;
        }
    }
}

static u32 yield_counter = 0;

void scheduler_yield() {
    if (!current_process) return;
    current_process->time_slice = DEFAULT_QUANTUM;

    /* Periodically return to shell so keyboard_poll() gets a chance to run */
    if (++yield_counter % 5 == 0 && shell_ctx) {
        current_process->state = ProcessState::READY;
        context_switch_asm(&current_process->context, shell_ctx);
        current_process->state = ProcessState::RUNNING;
        return;
    }

    PCB* to = pick_next();
    if (to && to != current_process) {
        current_process->state = ProcessState::READY;
        context_switch(&current_process->context, to);
        current_process->state = ProcessState::RUNNING;
    } else if (shell_ctx) {
        current_process->state = ProcessState::READY;
        context_switch_asm(&current_process->context, shell_ctx);
    }
}

void scheduler_sleep(u32 ticks) {
    if (!current_process) return;
    current_process->state = ProcessState::BLOCKED;
    current_process->sleep_ticks = ticks;
    current_process->time_slice = DEFAULT_QUANTUM;

    PCB* to = pick_next();
    if (to && to != current_process) {
        context_switch(&current_process->context, to);
        current_process->state = ProcessState::RUNNING;
    } else if (shell_ctx) {
        context_switch_asm(&current_process->context, shell_ctx);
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
    if (!current_process) return;
    current_process->state = ProcessState::EXIT;
    current_process->time_slice = DEFAULT_QUANTUM;

    PCB* next = pick_next();
    if (next) {
        context_switch(&current_process->context, next);
    } else if (shell_ctx) {
        context_switch_asm(&current_process->context, shell_ctx);
    }
}

bool scheduler_kill(u32 pid) {
    for (u32 i = 0; i < process_count; ++i) {
        if (all_processes[i]->pid == pid) {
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

PCB* scheduler_current() {
    return current_process;
}
