#pragma once
#include "kernel.h"

#define FAT32_EOF  0x0FFFFFF8

struct FAT32Info {
    u32  partition_lba;
    u16  bytes_per_sector;
    u8   sectors_per_cluster;
    u32  reserved_sectors;
    u8   fat_count;
    u32  sectors_per_fat;
    u32  root_cluster;
    u32  fat_lba;
    u32  data_lba;
    u32  total_sectors;
    bool mounted;
};

int  fat32_mount();
int  fat32_read_file(u32 dir_cluster, const char* name, u8* buf, u32* out_size);
int  fat32_write_file(u32 dir_cluster, const char* name, const u8* buf, u32 size);
void fat32_list(u32 dir_cluster);
int  fat32_mkdir(u32 dir_cluster, const char* name);
int  fat32_find_entry(u32 dir_cluster, const char* name, u32* out_cluster, u8* out_attr);

/* Directory entry returned by fat32_read_dir callback */
struct FAT32DirEntry {
    char name[13];
    u8   attr;
    u32  size;
    u32  cluster;
};

/* Delete a file or empty directory by name. Returns 0 on success, -1 on error. */
int  fat32_delete(u32 dir_cluster, const char* name);

/* Callback-based directory listing: calls cb(entry, user) for each entry.
   Returns 0 on success, -1 on error. If cb returns non-zero, iteration stops. */
typedef int (*fat32_dir_callback)(const FAT32DirEntry* entry, void* user);
int  fat32_read_dir(u32 dir_cluster, fat32_dir_callback cb, void* user);
