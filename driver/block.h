#pragma once
#include "kernel.h"

#define BLOCK_SECTOR_SIZE  512

int  block_init();
int  block_read_sector(u32 lba, u8* buf);
int  block_write_sector(u32 lba, const u8* buf);
