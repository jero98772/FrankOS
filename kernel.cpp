#include "kernel.h"
#include "memory.h"
#include "interrupt.h"
#include "scheduler.h"
#include "process.h"
#include "filesystem.h"
#include "driver/screen.h"
#include "driver/keyboard.h"

[[noreturn]] void kernel_panic(const char* message) {
    csr_clear_bits(0x304, 0x8);

    /* Write directly to UART at 0x10000000 */
    volatile u8* uart = (volatile u8*)0x10000000;
    const char* prefix = "KERNEL PANIC: ";
    for (const char* p = prefix; *p; ++p) {
        while (!(*(volatile u32*)(uart + 5) & (1 << 5)));
        *uart = *p;
    }
    for (const char* p = message; *p; ++p) {
        while (!(*(volatile u32*)(uart + 5) & (1 << 5)));
        *uart = *p;
    }
    while (!(*(volatile u32*)(uart + 5) & (1 << 5)));
    *uart = '\n';

    for (;;) wfi();
}

static char* itoa(u32 n, char* buf, int base = 10) {
    if (n == 0) { buf[0] = '0'; buf[1] = 0; return buf; }
    char tmp[32];
    int i = 0;
    while (n > 0) {
        int d = n % base;
        tmp[i++] = (d < 10) ? ('0' + d) : ('a' + d - 10);
        n /= base;
    }
    int j = 0;
    while (i > 0) buf[j++] = tmp[--i];
    buf[j] = 0;
    return buf;
}

static void cmd_help() {
    screen_puts("MyOS Shell Commands:\n");
    screen_puts("  help           — show this message\n");
    screen_puts("  clear          — clear the screen\n");
    screen_puts("  meminfo        — show heap allocation statistics\n");
    screen_puts("  ps             — list all processes (with priority)\n");
    screen_puts("  spawn          — spawn a background counter task\n");
    screen_puts("  spawn counter  — same as above\n");
    screen_puts("  spawn beacon   — spawn a periodic '.'/'B' task\n");
    screen_puts("  spawn sleeper  — spawn a sleep/demo task\n");
    screen_puts("  spawn all      — spawn all three demo tasks\n");
    screen_puts("  kill <pid>     — kill process with PID n\n");
    screen_puts("  nice <pid> <p> — set process priority (1-20)\n");
    screen_puts("  yield          — yield CPU to next process\n");
    screen_puts("  cd [dir]       — change current directory (default: /)\n");
    screen_puts("  ls [dir]       — list directory contents (default: .)\n");
    screen_puts("  cat <f>        — print file contents\n");
    screen_puts("  edit <f>       — edit file (Ctrl+S save, Ctrl+Q cancel)\n");
    screen_puts("  write <f>      — write 'Hello' to file\n");
    screen_puts("  mkdir <d>      — create a directory\n");
    screen_puts("  poweroff       — shut down the system\n");
    screen_puts("  tick           — show interrupt tick counter\n");
}

static void cmd_clear() {
    screen_clear();
}

static void cmd_meminfo() {
    HeapStats stats = memory_stats();
    char buf[16];
    screen_puts("Heap start : 0x"); screen_puts(itoa(stats.heap_start, buf, 16)); screen_putc('\n');
    screen_puts("Total bytes: ");   screen_puts(itoa(stats.total_bytes, buf)); screen_putc('\n');
    screen_puts("Used  bytes: ");   screen_puts(itoa(stats.used_bytes, buf)); screen_putc('\n');
    screen_puts("Free  bytes: ");   screen_puts(itoa(stats.free_bytes, buf)); screen_putc('\n');
    screen_puts("Num blocks : ");   screen_puts(itoa(stats.num_blocks, buf)); screen_putc('\n');
}

static void cmd_ps() {
    scheduler_list_processes();
}

/* ── Background demo processes ─────────────────────────────────────────── */

/* Counter: prints an incrementing number every ~50 ticks */
static void counter_task() {
    u32 count = 0;
    char buf[16];
    for (;;) {
        for (u32 w = 0; w < 5; ++w) scheduler_yield();  // ~50 ticks
        bg_puts("[counter: ");
        bg_puts(itoa(count++, buf));
        bg_puts("]\n");
    }
}

/* Beacon: prints "." every ~20 ticks, "B" every ~100 ticks */
static void beacon_task() {
    u32 tick = 0;
    for (;;) {
        for (u32 w = 0; w < 2; ++w) scheduler_yield();  // ~20 ticks
        ++tick;
        if (tick % 5 == 0)
            bg_puts("B");
        else
            bg_puts(".");
    }
}

/* Sleeper: demonstrates BLOCKED state via scheduler_sleep */
static void sleeper_task() {
    char buf[16];
    u32 count = 0;
    for (;;) {
        bg_puts("[sleeper ");
        bg_puts(itoa(count++, buf));
        bg_puts(": Zzz... ");

        scheduler_sleep(150);  // BLOCKED for 150 ticks (~1.5s)

        bg_puts("awake!]\n");
    }
}

/* ── Spawn commands ────────────────────────────────────────────────────── */

static PCB* do_spawn(const char* name, void (*fn)(), u32 pri) {
    PCB* p = process_create(name, fn);
    if (!p) { screen_puts("Error: create failed\n"); return 0; }
    p->priority = pri;
    scheduler_add_process(p);
    char buf[8];
    screen_puts("Spawned '"); screen_puts(p->name);
    screen_puts("' PID "); screen_puts(itoa(p->pid, buf));
    screen_puts(" pri "); screen_puts(itoa(p->priority, buf)); screen_putc('\n');
    return p;
}

static void cmd_spawn_counter() { do_spawn("counter",  counter_task,  10); }
static void cmd_spawn_beacon()  { do_spawn("beacon",   beacon_task,   12); }
static void cmd_spawn_sleeper() { do_spawn("sleeper",  sleeper_task,   8); }
static void cmd_spawn_all() {
    cmd_spawn_counter();
    cmd_spawn_beacon();
    cmd_spawn_sleeper();
}



static void cmd_kill(const char* arg) {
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

static void cmd_yield() {
    screen_puts("Yielding...\n");
    scheduler_yield();
    screen_puts("Back in shell.\n");
}

static void cmd_nice(const char* arg) {
    u32 pid = 0, pri = 0;
    const char* p = arg;
    while (*p >= '0' && *p <= '9') { pid = pid * 10 + (*p - '0'); ++p; }
    if (*p == ' ') ++p;
    while (*p >= '0' && *p <= '9') { pri = pri * 10 + (*p - '0'); ++p; }
    if (pid == 0 || pri == 0) {
        screen_puts("Usage: nice <pid> <priority (1-20)>\n");
        return;
    }
    if (scheduler_set_priority(pid, pri)) {
        char buf[8];
        screen_puts("PID "); screen_puts(itoa(pid, buf));
        screen_puts(" priority set to "); screen_puts(itoa(pri, buf)); screen_putc('\n');
    } else {
        screen_puts("PID not found\n");
    }
}

static void cmd_ls(const char* path) {
    fs_list(path ? path : ".");
}

static void cmd_cd(const char* path) {
    if (!path) path = "/";
    if (fs_setcwd(path) == 0) {
        screen_puts(path); screen_putc('\n');
    } else {
        screen_puts("Error: no such directory\n");
    }
}

static void cmd_cat(const char* filename) {
    char buf[512];
    int n = fs_read(filename, buf, sizeof(buf) - 1);
    if (n < 0) {
        screen_puts("Error: file not found: "); screen_puts(filename); screen_putc('\n');
        return;
    }
    buf[n] = 0;
    screen_puts(buf); screen_putc('\n');
}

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

static void cmd_mkdir(const char* name) {
    if (fs_mkdir(name) == 0)
        screen_puts("Directory created.\n");
    else
        screen_puts("Error: could not create directory\n");
}

static void cmd_poweroff() {
    screen_puts("Powering off...\n");
    volatile u32* test_dev = (volatile u32*)0x100000;
    *test_dev = 0x5555;
    for (;;) {}  // Should not return
}

extern u32 g_tick_count;
static void cmd_tick() {
    char buf[16];
    screen_puts("Tick count: "); screen_puts(itoa(g_tick_count, buf)); screen_putc('\n');
}

// ─── Simple text editor ──────────────────────────────────────────────────────
#define EDIT_BUF_SIZE 4096
static char edit_buf[EDIT_BUF_SIZE + 1];
static int  edit_len = 0;
static char edit_fn_save[128];
static bool editor_active = false;

static void editor_handle_char(char c) {
    if (c == 19) {
        edit_buf[edit_len] = 0;
        int n = fs_write(edit_fn_save, edit_buf, edit_len);
        char buf[16];
        if (n >= 0) {
            screen_puts("\n--- Saved "); screen_puts(itoa(n, buf)); screen_puts(" bytes ---\n");
        } else {
            screen_puts("\n--- Save failed ---\n");
        }
        editor_active = false;
        screen_puts("myos> ");
        return;
    }
    if (c == 17) {
        editor_active = false;
        screen_puts("\n--- Cancelled ---\nmyos> ");
        return;
    }
    if (c == '\b') {
        if (edit_len > 0) {
            --edit_len;
            screen_putc('\b');
            screen_putc(' ');
            screen_putc('\b');
        }
        return;
    }
    if (c == '\n') {
        screen_putc('\n');
        if (edit_len < EDIT_BUF_SIZE)
            edit_buf[edit_len++] = '\n';
        return;
    }
    if (edit_len < EDIT_BUF_SIZE) {
        edit_buf[edit_len++] = c;
        screen_putc(c);
    }
}

static void cmd_edit(const char* filename) {
    // Save filename for Ctrl+S handler (copy to separate buffer)
    for (int i = 0; i < 127; ++i) {
        edit_fn_save[i] = filename[i];
        if (filename[i] == 0) break;
    }

    screen_puts("--- Editing: ");
    screen_puts(filename);
    screen_puts(" ---\n");

    char preview[512];
    int plen = fs_read(filename, preview, 511);
    if (plen < 0) plen = 0;
    preview[plen] = 0;

    if (plen > 0) {
        screen_set_color(VGA_COLOR_DARK_GREY, VGA_COLOR_BLACK);
        screen_puts(preview);
        if (preview[plen-1] != '\n') screen_putc('\n');
        screen_set_color(VGA_COLOR_LIGHT_GREY, VGA_COLOR_BLACK);
    }
    screen_puts("--- (Ctrl+S save, Ctrl+Q cancel) ---\n");
    edit_len = 0;
    edit_buf[0] = 0;
    editor_active = true;
}

static char input_buf[128];
static int  input_len = 0;

static void shell_handle_char(char c) {
    if (editor_active) {
        editor_handle_char(c);
        return;
    }
    if (c == '\n') {
        screen_putc('\n');
        input_buf[input_len] = 0;

        term_set_busy(false);   // allow background output during command execution

        const char* cmd = input_buf;

        if (streq(cmd, "help"))          cmd_help();
        else if (streq(cmd, "clear"))    cmd_clear();
        else if (streq(cmd, "meminfo"))  cmd_meminfo();
        else if (streq(cmd, "ps"))       cmd_ps();
        else if (streq(cmd, "yield"))    cmd_yield();
        else if (streq(cmd, "tick"))     cmd_tick();
        else if (streq(cmd, "poweroff")) cmd_poweroff();
        else if (streq(cmd, "spawn") || streq(cmd, "spawn counter"))
            cmd_spawn_counter();
        else if (input_len == 12 && input_buf[0]=='s' && input_buf[1]=='p'
                                 && input_buf[2]=='a' && input_buf[3]=='w'
                                 && input_buf[4]=='n' && input_buf[5]==' '
                                 && input_buf[6]=='b' && input_buf[7]=='e'
                                 && input_buf[8]=='a' && input_buf[9]=='c'
                                 && input_buf[10]=='o' && input_buf[11]=='n')
            cmd_spawn_beacon();
        else if (input_len == 13 && input_buf[0]=='s' && input_buf[1]=='p'
                                 && input_buf[2]=='a' && input_buf[3]=='w'
                                 && input_buf[4]=='n' && input_buf[5]==' '
                                 && input_buf[6]=='s' && input_buf[7]=='l'
                                 && input_buf[8]=='e' && input_buf[9]=='e'
                                 && input_buf[10]=='p' && input_buf[11]=='e'
                                 && input_buf[12]=='r')
            cmd_spawn_sleeper();
        else if (input_len == 9 && input_buf[0]=='s' && input_buf[1]=='p'
                                && input_buf[2]=='a' && input_buf[3]=='w'
                                && input_buf[4]=='n' && input_buf[5]==' '
                                && input_buf[6]=='a' && input_buf[7]=='l'
                                && input_buf[8]=='l')
            cmd_spawn_all();
        else if (input_len > 5 && input_buf[0]=='n' && input_buf[1]=='i'
                                && input_buf[2]=='c' && input_buf[3]=='e'
                                && input_buf[4]==' ')
            cmd_nice(input_buf + 5);
        else if (input_len == 2 && input_buf[0]=='l' && input_buf[1]=='s')
            cmd_ls(0);
        else if (input_len > 3 && input_buf[0]=='l' && input_buf[1]=='s'
                                && input_buf[2]==' ')
            cmd_ls(input_buf + 3);
        else if (input_len == 2 && input_buf[0]=='c' && input_buf[1]=='d')
            cmd_cd(0);
        else if (input_len > 3 && input_buf[0]=='c' && input_buf[1]=='d'
                                && input_buf[2]==' ')
            cmd_cd(input_buf + 3);
        else if (input_len > 4 && input_buf[0]=='c' && input_buf[1]=='a'
                                && input_buf[2]=='t' && input_buf[3]==' ')
            cmd_cat(input_buf + 4);
        else if (input_len > 5 && input_buf[0]=='e' && input_buf[1]=='d'
                                && input_buf[2]=='i' && input_buf[3]=='t'
                                && input_buf[4]==' ')
            cmd_edit(input_buf + 5);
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

        input_len = 0;
        if (!editor_active) {
            term_flush();
            screen_puts("myos> ");
            term_set_busy(true);
        }
    } else if (c == '\b') {
        if (input_len > 0) {
            --input_len;
            screen_putc('\b');
        }
    } else if (input_len < 127) {
        input_buf[input_len++] = c;
        screen_putc(c);
    }
}

extern "C" void kernel_main() {
    screen_init();
    screen_set_color(VGA_COLOR_LIGHT_CYAN, VGA_COLOR_BLACK);
    screen_puts("===========================================\n");
    screen_puts("     MyOS — RISC-V Kernel v1.0            \n");
    screen_puts("===========================================\n");
    screen_set_color(VGA_COLOR_LIGHT_GREY, VGA_COLOR_BLACK);

    screen_puts("[INIT] Memory manager... ");
    memory_init();
    screen_puts("OK\n");

    screen_puts("[INIT] Interrupts (CLINT)... ");
    interrupt_init();
    screen_puts("OK\n");

    screen_puts("[INIT] Keyboard driver... ");
    keyboard_init();
    keyboard_set_handler(shell_handle_char);
    screen_puts("OK\n");

    screen_puts("[INIT] Scheduler... ");
    scheduler_init();
    screen_puts("OK\n");

    screen_puts("[INIT] Filesystem... ");
    filesystem_init();
    screen_puts("OK\n");

    /* Enable machine interrupts globally */
    csr_set_bits(0x300, 0x8);

    screen_set_color(VGA_COLOR_LIGHT_GREEN, VGA_COLOR_BLACK);
    screen_puts("\nBoot complete. Type 'help' for commands.\n\n");
    screen_set_color(VGA_COLOR_LIGHT_GREY, VGA_COLOR_BLACK);
    screen_puts("myos> ");

    /* Register the shell as a process so the scheduler can switch back to it */
    static CpuContext shell_ctx = {};
    scheduler_register_shell(&shell_ctx);

    for (;;) {
        keyboard_poll();
        scheduler_tick();
    }
}
