// =============================================================================
// memory.h — Kernel Heap Allocator Interface
// =============================================================================
#pragma once
#include "kernel.h"

// Statistics returned by memory_stats()
struct HeapStats {
    u32 heap_start;
    u32 total_bytes;
    u32 used_bytes;
    u32 free_bytes;
    u32 num_blocks;
};

// Initialise the heap allocator.  Must be called once before kmalloc/kfree.
void memory_init();

// Allocate `size` bytes from the kernel heap.  Returns nullptr on failure.
void* kmalloc(u32 size);

// Free a previously kmalloc'd pointer.
void kfree(void* ptr);

// Return current heap statistics.
HeapStats memory_stats();

// C++ global operator new/delete using kmalloc/kfree
void* operator new(size_t size);
void* operator new[](size_t size);
void operator delete(void* ptr);
void operator delete[](void* ptr);
void operator delete(void* ptr, size_t);
void operator delete[](void* ptr, size_t);
