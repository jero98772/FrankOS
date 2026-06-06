// =============================================================================
// kernel.cpp — Kernel Entry Point and Shell
// =============================================================================
// kernel_main() is called by the bootloader after switching to protected mode.
// It initialises every subsystem in dependency order, then runs an interactive
// shell that demonstrates all kernel features.
//
// Initialisation order matters:
//   1. Screen  — needed so every subsequent init can print status messages
//   2. Memory  — heap allocator; other subsystems may allocate during init
//   3. Interrupts — IDT + PIC; enables hardware IRQs
//   4. Keyboard — registers an IRQ1 handler (needs interrupts up first)
//   5. Scheduler  — creates the idle process
//   6. Filesystem — builds the in-memory VFS
// =============================================================================

#include "kernel.h"
#include "memory.h"
#include "interrupt.h"
#include "scheduler.h"
#include "process.h"
#include "filesystem.h"
#include "driver/screen.h"
#include "driver/keyboard.h"

// ─── Kernel panic ─────────────────────────────────────────────────────────────
// Called when the kernel encounters an unrecoverable error. Prints a message
// to the screen (using the direct VGA framebuffer, bypassing the screen driver
// in case the driver itself is broken) and halts with interrupts disabled.
[[noreturn]] void kernel_panic(const char* message) {
    cli();                                  // Disable interrupts — no more preemption

    // Write directly to the VGA text buffer at 0xB8000.
    // Each cell is 2 bytes: [character][attribute].
    // Attribute 0x4F = white text on red background.
    volatile u16* vga = (volatile u16*)0xB8000;
    const char* prefix = "KERNEL PANIC: ";
    u16 attr = 0x4F00;                      // White on red

    int col = 0;
    for (const char* p = prefix; *p; ++p, ++col)
        vga[col] = attr | (u8)*p;
    for (const char* p = message; *p; ++p, ++col)
        vga[col] = attr | (u8)*p;

    // Freeze the CPU forever
    for (;;) hlt();
}

// ─── Simple integer-to-string conversion ─────────────────────────────────────
// Used in the shell to print numbers. Returns a pointer to a static buffer.
static char* itoa(u32 n, char* buf, int base = 10) {
    if (n == 0) { buf[0] = '0'; buf[1] = 0; return buf; }
    char tmp[32];
    int i = 0;
    while (n > 0) {
        int d = n % base;
        tmp[i++] = (d < 10) ? ('0' + d) : ('a' + d - 10);
        n /= base;
    }
    // Reverse
    int j = 0;
    while (i > 0) buf[j++] = tmp[--i];
    buf[j] = 0;
    return buf;
}

// ─── Shell command handlers ───────────────────────────────────────────────────
// Each handler corresponds to one shell command.

// 'help' — list available commands
static void cmd_help() {
    screen_puts("MyOS Shell Commands:\n");
    screen_puts("  help      — show this message\n");
    screen_puts("  clear     — clear the screen\n");
    screen_puts("  meminfo   — show heap allocation statistics\n");
    screen_puts("  ps        — list all processes\n");
    screen_puts("  spawn     — create a new demo process\n");
    screen_puts("  kill <n>  — kill process with PID n\n");
    screen_puts("  yield     — yield CPU to next process\n");
    screen_puts("  ls        — list filesystem root\n");
    screen_puts("  cat <f>   — print file contents\n");
    screen_puts("  write <f> — write 'Hello' to file\n");
    screen_puts("  mkdir <d> — create a directory\n");
    screen_puts("  tick      — show interrupt tick counter\n");
}

// 'clear' — erase the screen
static void cmd_clear() {
    screen_clear();
}

// 'meminfo' — dump heap stats
static void cmd_meminfo() {
    HeapStats stats = memory_stats();
    char buf[16];
    screen_puts("Heap start : 0x"); screen_puts(itoa(stats.heap_start, buf, 16)); screen_putc('\n');
    screen_puts("Total bytes: ");   screen_puts(itoa(stats.total_bytes, buf)); screen_putc('\n');
    screen_puts("Used  bytes: ");   screen_puts(itoa(stats.used_bytes, buf)); screen_putc('\n');
    screen_puts("Free  bytes: ");   screen_puts(itoa(stats.free_bytes, buf)); screen_putc('\n');
    screen_puts("Num blocks : ");   screen_puts(itoa(stats.num_blocks, buf)); screen_putc('\n');
}

// 'ps' — print process table
static void cmd_ps() {
    scheduler_list_processes();
}

// 'spawn' — create a simple user process
static u32 spawn_counter = 0;

static void demo_process_fn() {
    // A contrived process that does a few iterations then exits.
    // In a real OS this would run in user space; here it runs in ring 0
    // for simplicity.
    for (int i = 0; i < 5; ++i) {
        // Yield the CPU after each "unit of work"
        scheduler_yield();
    }
    // process_exit() marks this PCB as EXIT and removes it from the run queue
    process_exit();
}

static void cmd_spawn() {
    char name[16] = "demo_";
    char buf[8];
    itoa(++spawn_counter, buf);
    // Concatenate name + counter
    int len = 5;
    for (char* p = buf; *p; ++p) name[len++] = *p;
    name[len] = 0;

    PCB* p = process_create(name, demo_process_fn);
    if (!p) {
        screen_puts("Error: could not create process\n");
        return;
    }
    scheduler_add_process(p);
    char pidbuf[8];
    screen_puts("Spawned process '"); screen_puts(p->name);
    screen_puts("' with PID ");
    screen_puts(itoa(p->pid, pidbuf)); screen_putc('\n');
}

// 'kill <n>' — kill a process by PID
static void cmd_kill(const char* arg) {
    // Parse the PID from the argument string
    u32 pid = 0;
    for (const char* p = arg; *p >= '0' && *p <= '9'; ++p)
        pid = pid * 10 + (*p - '0');

    if (pid == 0) {
        screen_puts("Usage: kill <pid>\n");
        return;
    }
    if (scheduler_kill(pid)) {
        char buf[8];
        screen_puts("Killed PID "); screen_puts(itoa(pid, buf)); screen_putc('\n');
    } else {
        screen_puts("PID not found\n");
    }
}

// 'yield' — hand CPU to the next process in the run queue
static void cmd_yield() {
    screen_puts("Yielding...\n");
    scheduler_yield();
    screen_puts("Back in shell.\n");
}

// 'ls' — list root directory
static void cmd_ls() {
    fs_list("/");
}

// 'cat <filename>' — print a file
static void cmd_cat(const char* filename) {
    char buf[256];
    int n = fs_read(filename, buf, sizeof(buf) - 1);
    if (n < 0) {
        screen_puts("Error: file not found: "); screen_puts(filename); screen_putc('\n');
        return;
    }
    buf[n] = 0;
    screen_puts(buf); screen_putc('\n');
}

// 'write <filename>' — write a demo string to a file
static void cmd_write(const char* filename) {
    const char* data = "Hello from MyOS kernel!\n";
    int n = fs_write(filename, data, strlen(data));
    if (n < 0) {
        screen_puts("Error: could not write file\n");
        return;
    }
    char buf[8];
    screen_puts("Wrote "); screen_puts(itoa(n, buf)); screen_puts(" bytes\n");
}

// 'mkdir <dirname>'
static void cmd_mkdir(const char* name) {
    if (fs_mkdir(name) == 0)
        screen_puts("Directory created.\n");
    else
        screen_puts("Error: could not create directory\n");
}

// 'tick' — show interrupt tick count
extern u32 g_tick_count;          // Defined in interrupt.cpp
static void cmd_tick() {
    char buf[16];
    screen_puts("Tick count: "); screen_puts(itoa(g_tick_count, buf)); screen_putc('\n');
}

// ─── Shell input processing ───────────────────────────────────────────────────
// Reads a line character by character from the keyboard driver, echoes it to
// the screen, and dispatches to the right command handler.

static char input_buf[128];
static int  input_len = 0;

// Called by the keyboard driver (via keyboard.cpp) each time a printable key
// is pressed. We accumulate characters until ENTER, then parse the command.
static void shell_handle_char(char c) {
    if (c == '\n') {
        screen_putc('\n');
        input_buf[input_len] = 0;       // Null-terminate

        // ── Dispatch ──────────────────────────────────────────────
        const char* cmd = input_buf;

        if (streq(cmd, "help"))         cmd_help();
        else if (streq(cmd, "clear"))   cmd_clear();
        else if (streq(cmd, "meminfo")) cmd_meminfo();
        else if (streq(cmd, "ps"))      cmd_ps();
        else if (streq(cmd, "spawn"))   cmd_spawn();
        else if (streq(cmd, "yield"))   cmd_yield();
        else if (streq(cmd, "ls"))      cmd_ls();
        else if (streq(cmd, "tick"))    cmd_tick();
        // Commands with arguments — check prefix then pass rest of string
        else if (input_len > 4 && input_buf[0]=='c' && input_buf[1]=='a'
                                && input_buf[2]=='t' && input_buf[3]==' ')
            cmd_cat(input_buf + 4);
        else if (input_len > 6 && input_buf[0]=='w' && input_buf[1]=='r'
                                && input_buf[2]=='i' && input_buf[3]=='t'
                                && input_buf[4]=='e' && input_buf[5]==' ')
            cmd_write(input_buf + 6);
        else if (input_len > 5 && input_buf[0]=='m' && input_buf[1]=='k'
                                && input_buf[2]=='d' && input_buf[3]=='i'
                                && input_buf[4]=='r' && input_buf[5]==' ')
            cmd_mkdir(input_buf + 6);
        else if (input_len > 5 && input_buf[0]=='k' && input_buf[1]=='i'
                                && input_buf[2]=='l' && input_buf[3]=='l'
                                && input_buf[4]==' ')
            cmd_kill(input_buf + 5);
        else if (input_len > 0)
            screen_puts("Unknown command. Type 'help'.\n");

        // Reset input buffer and print a new prompt
        input_len = 0;
        screen_puts("myos> ");
    } else if (c == '\b') {
        // Backspace
        if (input_len > 0) {
            --input_len;
            screen_putc('\b');
        }
    } else if (input_len < 127) {
        input_buf[input_len++] = c;
        screen_putc(c);
    }
}

// ─── kernel_main — OS entry point ─────────────────────────────────────────────
// The bootloader jumps here. Nothing is set up yet except the GDT and stack.
extern "C" void kernel_main() {
    // 1. Screen first — so we can print during init
    screen_init();
    screen_set_color(VGA_COLOR_LIGHT_CYAN, VGA_COLOR_BLACK);
    screen_puts("===========================================\n");
    screen_puts("     MyOS — Educational Kernel v1.0       \n");
    screen_puts("===========================================\n");
    screen_set_color(VGA_COLOR_LIGHT_GREY, VGA_COLOR_BLACK);

    // 2. Memory allocator
    screen_puts("[INIT] Memory manager... ");
    memory_init();
    screen_puts("OK\n");

    // 3. Interrupt subsystem (IDT + PIC remapping)
    screen_puts("[INIT] Interrupts (IDT/PIC)... ");
    interrupt_init();
    screen_puts("OK\n");

    // 4. Keyboard driver (registers IRQ1 handler)
    screen_puts("[INIT] Keyboard driver... ");
    keyboard_init();
    keyboard_set_handler(shell_handle_char);
    screen_puts("OK\n");

    // 5. Process scheduler (creates idle process)
    screen_puts("[INIT] Scheduler... ");
    scheduler_init();
    screen_puts("OK\n");

    // 6. Filesystem
    screen_puts("[INIT] Filesystem... ");
    filesystem_init();
    screen_puts("OK\n");

    // Enable hardware interrupts — from this point IRQs can fire
    sti();

    screen_set_color(VGA_COLOR_LIGHT_GREEN, VGA_COLOR_BLACK);
    screen_puts("\nBoot complete. Type 'help' for commands.\n\n");
    screen_set_color(VGA_COLOR_LIGHT_GREY, VGA_COLOR_BLACK);
    screen_puts("myos> ");

    // ── Main kernel loop ───────────────────────────────────────────────────────
    // The shell runs here. We do not build a proper user-space context switcher
    // in this tutorial OS, so the "shell" is just the kernel spinning with HLT
    // between keystrokes. The keyboard IRQ fires, calls shell_handle_char(),
    // and we resume here.
    for (;;) {
        hlt();                          // Wait for the next interrupt (saves power)
        // After returning from HLT, a timer tick or keyboard IRQ fired.
        // If the scheduler has a process ready to run, hand it the CPU.
        scheduler_tick();
    }
}
