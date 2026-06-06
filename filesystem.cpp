// =============================================================================
// filesystem.cpp — In-Memory Inode Filesystem
// =============================================================================
// Architecture:
//
//   Inode table (fixed array of MAX_INODES Inode structs)
//       │
//       ├── Inode 0 (root "/", type=DIR)
//       │       └── DirEntry[] → inode indices of children
//       ├── Inode 1 (type=FILE, name="readme.txt")
//       │       └── data[] (up to MAX_FILE_SIZE bytes)
//       └── ...
//
// Paths are simple Unix-style strings like "/readme.txt" or "/etc/motd".
// We only support a single level of directories in this tutorial (no recursive
// traversal), but the structure could be extended to arbitrary depth.
//
// An Inode can be either:
//   FILE — has a data buffer and a size
//   DIR  — has an array of DirEntry (name + inode index)
// =============================================================================

#include "filesystem.h"
#include "driver/screen.h"

// ─── Limits ───────────────────────────────────────────────────────────────────
constexpr u32 MAX_INODES      = 64;
constexpr u32 MAX_FILE_SIZE   = 1024;   // 1 KB per file
constexpr u32 MAX_FILENAME    = 32;
constexpr u32 MAX_DIR_ENTRIES = 16;     // Files/dirs per directory

// ─── Inode types ─────────────────────────────────────────────────────────────
enum class InodeType : u8 { UNUSED = 0, FILE = 1, DIR = 2 };

// ─── Directory entry ──────────────────────────────────────────────────────────
struct DirEntry {
    char name[MAX_FILENAME];
    u32  inode_idx;          // Index into inode_table[]
    bool used;
};

// ─── Inode ────────────────────────────────────────────────────────────────────
struct Inode {
    InodeType type;
    char      name[MAX_FILENAME];
    // File data (only used when type == FILE)
    u8        data[MAX_FILE_SIZE];
    u32       size;
    // Directory entries (only used when type == DIR)
    DirEntry  entries[MAX_DIR_ENTRIES];
    u32       entry_count;
};

// ─── Global inode table ───────────────────────────────────────────────────────
static Inode inode_table[MAX_INODES];
static u32   inode_count = 0;

// ─── alloc_inode ──────────────────────────────────────────────────────────────
static u32 alloc_inode() {
    for (u32 i = 0; i < MAX_INODES; ++i) {
        if (inode_table[i].type == InodeType::UNUSED) {
            memset(&inode_table[i], 0, sizeof(Inode));
            ++inode_count;
            return i;
        }
    }
    return (u32)-1;    // No free inodes
}

// ─── lookup: find an inode by path ───────────────────────────────────────────
// Supports paths like "/" or "/filename" (single level only).
// Returns inode index or -1 if not found.
static u32 lookup(const char* path) {
    if (!path || path[0] != '/') return (u32)-1;

    // Root directory is always inode 0
    if (path[1] == 0) return 0;

    // Strip leading '/'
    const char* name = path + 1;

    // Search root directory's entries
    Inode& root = inode_table[0];
    for (u32 i = 0; i < MAX_DIR_ENTRIES; ++i) {
        if (root.entries[i].used && streq(root.entries[i].name, name))
            return root.entries[i].inode_idx;
    }
    return (u32)-1;
}

// ─── dir_add_entry ────────────────────────────────────────────────────────────
// Add a child (by inode index) to a directory inode.
static bool dir_add_entry(Inode& dir, const char* name, u32 child_idx) {
    for (u32 i = 0; i < MAX_DIR_ENTRIES; ++i) {
        if (!dir.entries[i].used) {
            int j = 0;
            while (name[j] && j < (int)MAX_FILENAME - 1) {
                dir.entries[i].name[j] = name[j]; ++j;
            }
            dir.entries[i].name[j]   = 0;
            dir.entries[i].inode_idx = child_idx;
            dir.entries[i].used      = true;
            ++dir.entry_count;
            return true;
        }
    }
    return false;  // Directory full
}

// ─── filesystem_init ──────────────────────────────────────────────────────────
void filesystem_init() {
    memset(inode_table, 0, sizeof(inode_table));
    inode_count = 0;

    // Inode 0 = root directory "/"
    u32 root_idx = alloc_inode();   // Should be 0
    inode_table[root_idx].type = InodeType::DIR;
    inode_table[root_idx].name[0] = '/';
    inode_table[root_idx].name[1] = 0;

    // Create /readme.txt
    u32 idx = alloc_inode();
    inode_table[idx].type = InodeType::FILE;
    const char* readme_name = "readme.txt";
    int k = 0;
    while (readme_name[k]) { inode_table[idx].name[k] = readme_name[k]; ++k; }
    inode_table[idx].name[k] = 0;

    const char* readme_data =
        "Welcome to MyOS!\n"
        "This is an educational OS built to demonstrate:\n"
        "  - Bootloader, kernel, memory manager\n"
        "  - Interrupts, scheduler, processes\n"
        "  - Drivers and this filesystem\n"
        "Type 'help' for a list of shell commands.\n";
    u32 rdlen = 0;
    while (readme_data[rdlen]) {
        inode_table[idx].data[rdlen] = (u8)readme_data[rdlen];
        ++rdlen;
    }
    inode_table[idx].size = rdlen;
    dir_add_entry(inode_table[root_idx], "readme.txt", idx);

    // Create /motd
    idx = alloc_inode();
    inode_table[idx].type = InodeType::FILE;
    inode_table[idx].name[0]='m'; inode_table[idx].name[1]='o';
    inode_table[idx].name[2]='t'; inode_table[idx].name[3]='d';
    inode_table[idx].name[4]=0;
    const char* motd = "MyOS kernel loaded successfully.\n";
    u32 mlen = 0;
    while (motd[mlen]) { inode_table[idx].data[mlen] = (u8)motd[mlen]; ++mlen; }
    inode_table[idx].size = mlen;
    dir_add_entry(inode_table[root_idx], "motd", idx);

    // Create /etc directory
    u32 etc_idx = alloc_inode();
    inode_table[etc_idx].type = InodeType::DIR;
    inode_table[etc_idx].name[0]='e';
    inode_table[etc_idx].name[1]='t';
    inode_table[etc_idx].name[2]='c';
    inode_table[etc_idx].name[3]=0;
    dir_add_entry(inode_table[root_idx], "etc", etc_idx);
}

// ─── fs_read ──────────────────────────────────────────────────────────────────
int fs_read(const char* path, char* buf, u32 size) {
    u32 idx = lookup(path);
    if (idx == (u32)-1) return -1;
    Inode& node = inode_table[idx];
    if (node.type != InodeType::FILE) return -1;

    u32 bytes = (size < node.size) ? size : node.size;
    for (u32 i = 0; i < bytes; ++i) buf[i] = (char)node.data[i];
    return (int)bytes;
}

// ─── fs_write ─────────────────────────────────────────────────────────────────
int fs_write(const char* path, const char* buf, u32 size) {
    if (!path || path[0] != '/' || path[1] == 0) return -1;
    const char* filename = path + 1;

    // Find or create the inode
    u32 idx = lookup(path);
    if (idx == (u32)-1) {
        // Create new file
        idx = alloc_inode();
        if (idx == (u32)-1) return -1;
        inode_table[idx].type = InodeType::FILE;
        int k = 0;
        while (filename[k] && k < (int)MAX_FILENAME - 1) {
            inode_table[idx].name[k] = filename[k]; ++k;
        }
        inode_table[idx].name[k] = 0;
        dir_add_entry(inode_table[0], filename, idx);
    }

    Inode& node = inode_table[idx];
    if (node.type != InodeType::FILE) return -1;

    u32 bytes = (size < MAX_FILE_SIZE) ? size : MAX_FILE_SIZE;
    for (u32 i = 0; i < bytes; ++i) node.data[i] = (u8)buf[i];
    node.size = bytes;
    return (int)bytes;
}

// ─── fs_mkdir ─────────────────────────────────────────────────────────────────
int fs_mkdir(const char* path) {
    if (!path || path[0] != '/' || path[1] == 0) return -1;
    const char* dirname = path + 1;

    if (lookup(path) != (u32)-1) return -1;   // Already exists

    u32 idx = alloc_inode();
    if (idx == (u32)-1) return -1;
    inode_table[idx].type = InodeType::DIR;
    int k = 0;
    while (dirname[k] && k < (int)MAX_FILENAME - 1) {
        inode_table[idx].name[k] = dirname[k]; ++k;
    }
    inode_table[idx].name[k] = 0;

    if (!dir_add_entry(inode_table[0], dirname, idx)) {
        inode_table[idx].type = InodeType::UNUSED;
        return -1;
    }
    return 0;
}

// ─── fs_list ──────────────────────────────────────────────────────────────────
void fs_list(const char* path) {
    u32 idx = lookup(path);
    if (idx == (u32)-1) {
        screen_puts("ls: no such directory\n");
        return;
    }
    Inode& dir = inode_table[idx];
    if (dir.type != InodeType::DIR) {
        screen_puts("ls: not a directory\n");
        return;
    }

    screen_puts("Type  Name\n");
    screen_puts("----  ----\n");
    for (u32 i = 0; i < MAX_DIR_ENTRIES; ++i) {
        if (!dir.entries[i].used) continue;
        u32 child = dir.entries[i].inode_idx;
        Inode& c = inode_table[child];
        if (c.type == InodeType::DIR)  screen_puts("dir   ");
        else                            screen_puts("file  ");
        screen_puts(dir.entries[i].name);
        if (c.type == InodeType::FILE) {
            // Show file size
            screen_puts("  (");
            char buf[8]; u32 s = c.size; int pi = 0;
            if (s == 0) buf[pi++] = '0';
            else { char tmp[8]; int ti=0; while(s>0){tmp[ti++]='0'+(s%10);s/=10;} while(ti>0) buf[pi++]=tmp[--ti]; }
            buf[pi]=0;
            screen_puts(buf); screen_puts(" bytes)");
        }
        screen_putc('\n');
    }
}
