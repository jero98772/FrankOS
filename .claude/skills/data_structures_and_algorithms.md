# Data Structures and Algorithms Skill

Patterns used within FrankOS.

## Free-List Allocator (`kernel/memory/`)
- Doubly-linked list of `BlockHeader` structs (size, free flag, next/prev)
- First-fit search on `kmalloc`
- Split on over-size allocation (min block size = 32 bytes)
- Coalesce adjacent free blocks on `kfree`

## Process Queue (`kernel/scheduler/`)
- Singly-linked list of `PCB` nodes (`next` pointer)
- Ready queue: round-robin order
- Round-robin: move head to tail on each context switch
- Priority: higher-priority processes get more ticks per round

## FAT32 (`drivers/fat32.cpp`)
- Cluster chain traversal via FAT table (array of 32-bit entries)
- Directory entries: fixed-size 32-byte records (8.3 names)
- LBA calculation: `data_lba + (cluster - 2) * sectors_per_cluster`

## In-Memory String Handling
- `streq` from `kernel.h` for string comparison
- `itoa` in `kernel.cpp` for integer-to-string (various bases)
- No dynamic allocation for strings — fixed buffers on stack
