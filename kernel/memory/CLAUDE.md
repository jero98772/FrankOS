# kernel/memory — Heap Allocator

First-fit free-list heap allocator.

## Key Functions
- `memory_init()` — carve heap region, create initial free block
- `kmalloc(size)` — allocate (first-fit, split oversized blocks)
- `kfree(ptr)` — free and coalesce adjacent free blocks
- `memory_stats()` — return HeapStats (total/used/free/num_blocks)

## Key Types
- `HeapStats` — `{heap_start, total_bytes, used_bytes, free_bytes, num_blocks}`

## Dependencies
- `kernel.h` (types)
- drivers: screen (for debug output)
