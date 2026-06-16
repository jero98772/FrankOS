// =============================================================================
// memory.cpp — First-Fit Free-List Heap Allocator
// =============================================================================
// This implements a classical "free list" heap allocator.
//
// How it works:
//   ┌──────────────────────────────────────────────────────────┐
//   │  BlockHeader │ user data ... │ BlockHeader │ user data   │
//   └──────────────────────────────────────────────────────────┘
//
// The heap is a contiguous region of physical memory from HEAP_START to
// HEAP_END.  Every allocation is preceded by a BlockHeader that records:
//   - size     : total block size including the header
//   - free     : whether this block is available
//   - next/prev: links forming a doubly-linked list of ALL blocks
//
// kmalloc:
//   Walk the list looking for a free block that fits (first-fit).
//   If the found block is much larger than needed, split it.
//
// kfree:
//   Mark the block free.  Coalesce with adjacent free blocks to prevent
//   fragmentation.
//
// This is intentionally simple — it is not thread-safe (we rely on the
// single-CPU assumption for this educational OS) and not optimised for
// speed, but it is correct and easy to understand.
// =============================================================================

#include "memory.h"
#include "driver/screen.h"

// ─── Block header ─────────────────────────────────────────────────────────────
// Every heap allocation is preceded by this header.
// sizeof(BlockHeader) must be a multiple of 4 (alignment) — it is 16 bytes.
struct BlockHeader {
    u32          size;  // Total bytes in this block including this header
    u32          free;  // 1 if available for allocation, 0 if in use
    BlockHeader* next;  // Next block in the list (nullptr for last)
    BlockHeader* prev;  // Previous block (nullptr for first)
};

constexpr u32 HEADER_SIZE = sizeof(BlockHeader); // 16 bytes

// Minimum split threshold: don't split a block unless the remainder is at
// least MIN_BLOCK_SIZE bytes (header + some usable space).
constexpr u32 MIN_BLOCK_SIZE = HEADER_SIZE + 16;

// ─── Heap state ───────────────────────────────────────────────────────────────
static BlockHeader* heap_head = nullptr;  // First block in the list

// ─── memory_init ──────────────────────────────────────────────────────────────
// Set up a single large free block covering the entire heap region.
void memory_init() {
    // The heap lives at a fixed physical address defined in kernel.h.
    heap_head = (BlockHeader*)HEAP_START;
    heap_head->size = HEAP_END - HEAP_START;
    heap_head->free = 1;
    heap_head->next = nullptr;
    heap_head->prev = nullptr;
}

// ─── split_block ──────────────────────────────────────────────────────────────
// After finding a free block, if it is significantly larger than needed,
// carve off the tail as a new free block and shrink the current block.
static void split_block(BlockHeader* blk, u32 needed_size) {
    // Only split if leftover is large enough to be useful
    if (blk->size < needed_size + MIN_BLOCK_SIZE) return;

    // Create a new header at offset `needed_size` from the start of `blk`
    u8* raw = (u8*)blk;
    BlockHeader* new_blk = (BlockHeader*)(raw + needed_size);
    new_blk->size = blk->size - needed_size;
    new_blk->free = 1;
    new_blk->next = blk->next;
    new_blk->prev = blk;

    if (blk->next) blk->next->prev = new_blk;
    blk->next = new_blk;
    blk->size = needed_size;
}

// ─── coalesce ─────────────────────────────────────────────────────────────────
// After freeing a block, merge it with adjacent free neighbours to reduce
// fragmentation.
static void coalesce(BlockHeader* blk) {
    // Merge with next block if it's free
    if (blk->next && blk->next->free) {
        blk->size += blk->next->size;
        blk->next = blk->next->next;
        if (blk->next) blk->next->prev = blk;
    }
    // Merge with previous block if it's free
    if (blk->prev && blk->prev->free) {
        blk->prev->size += blk->size;
        blk->prev->next = blk->next;
        if (blk->next) blk->next->prev = blk->prev;
        // blk is now absorbed into prev; caller should not use blk again
    }
}

// ─── kmalloc ──────────────────────────────────────────────────────────────────
// Allocate at least `size` bytes.  Returns a pointer to the usable region
// (i.e., just past the BlockHeader), or nullptr if the heap is exhausted.
void* kmalloc(u32 size) {
    if (size == 0) return nullptr;

    // Round up to 4-byte alignment
    size = (size + 3) & ~3u;
    u32 total_size = size + HEADER_SIZE;

    // Walk the free list looking for a suitable block (first-fit)
    BlockHeader* blk = heap_head;
    while (blk) {
        if (blk->free && blk->size >= total_size) {
            // Found a fit — split if it's too large
            split_block(blk, total_size);
            blk->free = 0;
            // Return pointer to the byte immediately after the header
            return (void*)((u8*)blk + HEADER_SIZE);
        }
        blk = blk->next;
    }

    // No suitable block found — out of memory
    return nullptr;
}

// ─── kfree ────────────────────────────────────────────────────────────────────
// Release a previously kmalloc'd pointer.
void kfree(void* ptr) {
    if (!ptr) return;

    // Recover the block header by moving backward by HEADER_SIZE bytes
    BlockHeader* blk = (BlockHeader*)((u8*)ptr - HEADER_SIZE);

    // Sanity: only free if actually allocated
    if (blk->free) return;     // Double-free guard (silent in this simple impl)

    blk->free = 1;
    coalesce(blk);              // Merge adjacent free blocks
}

// ─── C++ global operator new/delete (using kmalloc/kfree) ───────────────
void* operator new(size_t size) { return kmalloc(size); }
void* operator new[](size_t size) { return kmalloc(size); }
void operator delete(void* ptr) { kfree(ptr); }
void operator delete[](void* ptr) { kfree(ptr); }
void operator delete(void* ptr, size_t) { kfree(ptr); }
void operator delete[](void* ptr, size_t) { kfree(ptr); }

// ─── memory_stats ─────────────────────────────────────────────────────────────
HeapStats memory_stats() {
    HeapStats s{};
    s.heap_start  = HEAP_START;
    s.total_bytes = HEAP_END - HEAP_START;

    BlockHeader* blk = heap_head;
    while (blk) {
        ++s.num_blocks;
        if (blk->free)
            s.free_bytes += blk->size - HEADER_SIZE;
        else
            s.used_bytes += blk->size - HEADER_SIZE;
        blk = blk->next;
    }
    return s;
}
