#include "filesystem.h"
#include "driver/screen.h"
#include "driver/block.h"
#include "driver/fat32.h"

static u32  current_dir_cluster = 0;   // 0 = root
static bool fs_initialized = false;

// Path resolution: extract the filename and determine parent cluster.
// Returns the parent directory cluster (0 = root), and writes the filename
// into `out_name` (up to 12 chars, 8.3 safe).
static u32 resolve_path(const char* path, char* out_name) {
    const char* name = path;
    u32 parent = current_dir_cluster;

    if (!path || path[0] == 0) {
        out_name[0] = 0;
        return 0;
    }

    if (name[0] == '/') {
        parent = 0;
        if (name[1] == 0) { out_name[0] = 0; return 0; }
        name++;
    }

    if (name[0] == '.' && name[1] == 0) { out_name[0] = 0; return parent; }
    if (name[0] == '.' && name[1] == '.' && name[2] == 0) { out_name[0] = 0; return 0; }

    int i = 0;
    while (name[i] && i < 11) { out_name[i] = name[i]; ++i; }
    out_name[i] = 0;
    return parent;
}

void filesystem_init() {
    if (block_init() != 0) {
        screen_puts("filesystem: no block device\n");
        return;
    }
    if (fat32_mount() != 0) {
        screen_puts("filesystem: mount failed\n");
        return;
    }
    fs_initialized = true;
    current_dir_cluster = 0;
    screen_puts("filesystem: FAT32 ready\n");
}

int fs_read(const char* path, char* buf, u32 size) {
    if (!fs_initialized) return -1;
    char name[12];
    u32 parent = resolve_path(path, name);
    if (name[0] == 0) return -1;
    u32 file_size = 0;
    if (fat32_read_file(parent, name, (u8*)buf, &file_size)) return -1;
    return (file_size < size) ? (int)file_size : (int)size;
}

int fs_write(const char* path, const char* buf, u32 size) {
    if (!fs_initialized) return -1;
    char name[12];
    u32 parent = resolve_path(path, name);
    if (name[0] == 0) return -1;
    return fat32_write_file(parent, name, (const u8*)buf, size) ? -1 : (int)size;
}

int fs_mkdir(const char* path) {
    if (!fs_initialized) return -1;
    char name[12];
    u32 parent = resolve_path(path, name);
    if (name[0] == 0) return -1;
    return fat32_mkdir(parent, name) ? -1 : 0;
}

void fs_list(const char* path) {
    if (!fs_initialized) {
        screen_puts("ls: filesystem not available\n");
        return;
    }
    char name[12];
    u32 parent = resolve_path(path, name);
    u32 dc = 0;
    if (name[0] == 0) {
        dc = parent;  // Current dir or root
    } else {
        // Look up the subdirectory
        if (fat32_find_entry(parent, name, &dc, 0) || dc == 0) {
            screen_puts("ls: no such directory\n");
            return;
        }
    }
    fat32_list(dc);
}

int fs_setcwd(const char* path) {
    if (!fs_initialized) return -1;
    char name[12];
    u32 parent = resolve_path(path, name);
    if (name[0] == 0) {
        current_dir_cluster = parent;
        return 0;
    }
    u32 cluster;
    u8 attr;
    if (fat32_find_entry(parent, name, &cluster, &attr)) return -1;
    if (!(attr & 0x10)) return -1;   // Not a directory
    current_dir_cluster = cluster;
    return 0;
}
