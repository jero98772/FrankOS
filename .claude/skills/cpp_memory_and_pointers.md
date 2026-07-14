# C++ Memory and Pointers Skill

Freestanding memory management patterns in FrankOS.

## Heap Allocation
- `kmalloc(size)` — first-fit free-list allocator (`kernel/memory/`)
- `kfree(ptr)` — coalesces adjacent free blocks
- No `new`/`delete` operators — use `kmalloc`/`kfree` directly
- `memory_init()` must be called before any allocation

## Memory Regions
- Kernel: `0x80000000` (KERNEL_BASE)
- Heap: `0x80200000` (HEAP_START) to `0x80800000` (HEAP_END)
- UART: `0x10000000`
- CLINT: `0x02000000`
- PCI ECAM: `0x30000000`
- VirtIO MMIO: `0x10001000`

## Pointer Patterns
- MMIO access: use `volatile` pointers
  ```cpp
  volatile u32* reg = (volatile u32*)0x10000000;
  ```
- Use `mmio_read32`/`mmio_write32` helpers from `kernel.h`
- DMA buffers must be aligned (use `__attribute__((aligned(N)))`)
- No virtual memory — all physical addresses are identity-mapped

## Safety
- No null pointer checks are automatic — check `kmalloc` return
- No address sanitizer available
- Stack is limited (8 KB per process, 16 KB for boot)
