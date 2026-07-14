# FrankOS — CLAUDE.md

## Build & Run
```bash
make              # build myos.bin
make run          # QEMU serial console
make run-gui      # QEMU with VGA window
make clean        # remove build artifacts
```

## Project Structure
```
FrankOS/
├── arch/linker.ld        Linker script (RISC-V)
├── boot/start.S          Boot entry, trap handler, context switch
├── kernel/
│   ├── core/             kernel_main(), shell, shared types (kernel.h)
│   ├── memory/           First-fit free-list heap allocator
│   ├── interrupt/        CLINT timer + trap dispatch
│   ├── scheduler/        Round-robin preemptive scheduler
│   ├── process/          PCB, context, process_create/exit
│   ├── filesystem/       FAT32 filesystem abstraction
│   └── pci/              PCI ECAM config space access
├── drivers/
│   ├── screen/uart       UART (NS16550A) + ANSI terminal driver
│   ├── keyboard/         UART-based keyboard input
│   ├── framebuffer/      PCI framebuffer (640×480×32)
│   ├── font/             8×8 pixel font bitmap
│   ├── block/            VirtIO block device driver
│   └── fat32/            FAT32 filesystem driver
├── build/                Build output
├── Makefile
├── CLAUDE.md
├── LICENSE
└── README.md
```

## Code Conventions
- C++17 (`std=c++17`), freestanding, no exceptions or RTTI
- RISC-V 32-bit (`rv32im_zicsr`), ilp32 ABI
- Custom fixed-width integer types: `u8`, `u16`, `u32`, `u64`
- Headers use `#pragma once`
- Each kernel component in its own subdirectory under `kernel/`
- Include paths: `-Ikernel/* -Idrivers` (no directory prefix needed)

## Key Patterns
- **Memory**: `kmalloc`/`kfree` (first-fit free-list)
- **Drivers**: init function, then read/write/poll
- **Scheduler**: round-robin, `scheduler_yield()`, `scheduler_sleep(ticks)`
- **Filesystem**: `fs_read`/`fs_write`/`fs_list`/`fs_mkdir` abstraction over FAT32
- **Screen**: `screen_puts`, `screen_printf` (UART + optional framebuffer)

## Commands
- Build with `make` (requires `riscv64-unknown-elf` cross-toolchain)
- Clean build artifacts: `make clean`
