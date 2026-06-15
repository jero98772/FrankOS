#include "proc.h"
#include "driver/fat32.h"
#include "driver/screen.h"

static u32 proc_cluster = 0;

static void u32_to_str(u32 v, char* buf) {
    char tmp[12];
    int ti = 0;
    if (v == 0) { tmp[ti++] = '0'; }
    else { while (v > 0) { tmp[ti++] = '0' + (v % 10); v /= 10; } }
    int bi = 0;
    while (ti > 0) buf[bi++] = tmp[--ti];
    buf[bi] = 0;
}

/* ── Helpers for recursive delete ──────────────────────────────────────────── */
struct DelCtx { u32 cluster; };

static int del_cb(const FAT32DirEntry* entry, void* user) {
    DelCtx* ctx = (DelCtx*)user;
    if (!(entry->attr & 0x10))
        fat32_delete(ctx->cluster, entry->name);
    return 0;
}

static int purge_cb(const FAT32DirEntry* entry, void* user) {
    u32 parent = *(u32*)user;
    if (!(entry->attr & 0x10)) return 0;

    u32 pid_cluster = entry->cluster;
    DelCtx dctx = { pid_cluster };
    fat32_read_dir(pid_cluster, del_cb, &dctx);
    fat32_delete(parent, entry->name);
    return 0;
}

void proc_init() {
    u8 attr;
    if (fat32_find_entry(0, "PROC", &proc_cluster, &attr) != 0) {
        if (fat32_mkdir(0, "PROC") == 0) {
            fat32_find_entry(0, "PROC", &proc_cluster, &attr);
        }
    }
    if (!proc_cluster) return;

    /* Purge stale PID entries left over from a previous boot */
    fat32_read_dir(proc_cluster, purge_cb, &proc_cluster);
}

void proc_create_entry(PCB* pcb) {
    if (!proc_cluster || !pcb) return;

    char pid_str[12];
    u32_to_str(pcb->pid, pid_str);

    fat32_mkdir(proc_cluster, pid_str);

    u32 pid_cluster;
    u8 attr;
    if (fat32_find_entry(proc_cluster, pid_str, &pid_cluster, &attr) != 0)
        return;

    fat32_write_file(pid_cluster, "NAME", (const u8*)pcb->name, strlen(pcb->name));

    const char* state = process_state_name(pcb->state);
    fat32_write_file(pid_cluster, "STATE", (const u8*)state, strlen(state));

    char prio_str[12];
    u32_to_str(pcb->priority, prio_str);
    fat32_write_file(pid_cluster, "PRIORITY", (const u8*)prio_str, strlen(prio_str));

    char ticks_str[12];
    u32_to_str(pcb->total_ticks, ticks_str);
    fat32_write_file(pid_cluster, "TICKS", (const u8*)ticks_str, strlen(ticks_str));
}

void proc_update_state(PCB* pcb, ProcessState) {
    if (!proc_cluster || !pcb) return;

    char pid_str[12];
    u32_to_str(pcb->pid, pid_str);

    u32 pid_cluster;
    u8 attr;
    if (fat32_find_entry(proc_cluster, pid_str, &pid_cluster, &attr) != 0)
        return;

    const char* state = process_state_name(pcb->state);
    fat32_write_file(pid_cluster, "STATE", (const u8*)state, strlen(state));
}

void proc_remove_entry(PCB* pcb) {
    if (!proc_cluster || !pcb) return;

    char pid_str[12];
    u32_to_str(pcb->pid, pid_str);

    u32 pid_cluster;
    u8 attr;
    if (fat32_find_entry(proc_cluster, pid_str, &pid_cluster, &attr) != 0)
        return;

    /* Delete files inside the PID directory first, then the directory itself */
    DelCtx dctx = { pid_cluster };
    fat32_read_dir(pid_cluster, del_cb, &dctx);
    fat32_delete(proc_cluster, pid_str);
}

struct ListCtx {
    u32  count;
    char names[32][13];
    u8   attrs[32];
};

static int list_cb(const FAT32DirEntry* entry, void* user) {
    ListCtx* ctx = (ListCtx*)user;
    if (entry->attr & 0x10) {
        if (ctx->count < 32) {
            int i = 0;
            while (entry->name[i] && i < 12) {
                ctx->names[ctx->count][i] = entry->name[i];
                ++i;
            }
            ctx->names[ctx->count][i] = 0;
            ctx->attrs[ctx->count] = entry->attr;
            ++ctx->count;
        }
    }
    return 0;
}

void proc_list_processes() {
    if (!proc_cluster) { screen_puts("ps: /proc not available\n"); return; }

    ListCtx ctx;
    ctx.count = 0;

    fat32_read_dir(proc_cluster, list_cb, &ctx);

    if (ctx.count == 0) {
        screen_puts("  (no processes)\n");
        return;
    }

    screen_puts(" PID  STATE      NAME\n");
    screen_puts("----  ---------  ----\n");

    for (u32 i = 0; i < ctx.count; ++i) {
        /* Read files inside each PID directory */
        u32 pid_cluster;
        u8 attr;
        if (fat32_find_entry(proc_cluster, ctx.names[i], &pid_cluster, &attr) != 0)
            continue;

        char name_buf[33] = {};
        u32 sz;
        if (fat32_read_file(pid_cluster, "NAME", (u8*)name_buf, &sz) == 0)
            name_buf[sz < 32 ? sz : 32] = 0;

        char state_buf[16] = {};
        if (fat32_read_file(pid_cluster, "STATE", (u8*)state_buf, &sz) == 0)
            state_buf[sz < 15 ? sz : 15] = 0;

        char pid_buf[12];
        {
            const char* p = ctx.names[i];
            int j = 0;
            while (p[j]) { pid_buf[j] = p[j]; ++j; }
            pid_buf[j] = 0;
        }

        screen_puts("  ");
        screen_puts(pid_buf);
        screen_puts("   ");
        screen_puts(state_buf);
        screen_puts("  ");
        screen_puts(name_buf);
        screen_putc('\n');
    }
}
