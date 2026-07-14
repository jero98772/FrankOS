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
int  fat32_delete_file(u32 dir_cluster, const char* name);
void fat32_list(u32 dir_cluster);
int  fat32_mkdir(u32 dir_cluster, const char* name);
int  fat32_find_entry(u32 dir_cluster, const char* name, u32* out_cluster, u8* out_attr);
