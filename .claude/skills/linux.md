# Linux Skill

Linux concepts and comparisons relevant to FrankOS development.

## Linux vs FrankOS

| Concept | Linux | FrankOS |
|---------|-------|---------|
| CPU mode | Ring 0 (kernel) / Ring 3 (user) | M-mode only |
| MMU | Page tables, virtual memory | None (identity mapped) |
| Scheduler | CFS (O(1) with red-black tree) | Round-robin with priority |
| Processes | fork/exec model | process_create with function pointer |
| IPC | pipes, signals, shared mem, sockets | None yet |
| File systems | VFS + ext4/btrfs/etc | FAT32 via VirtIO block |
| Drivers | Loadable kernel modules | Compiled-in, init at boot |

## Build System
- Linux: `Kbuild` / `Makefile` with recursive make
- FrankOS: single `Makefile`, `riscv64-unknown-elf` cross-compiler

## Helpful Linux Commands for OS Dev
- `hexdump -C myos.bin | head` — inspect binary
- `readelf -a myos.bin` — examine ELF sections
- `riscv64-unknown-elf-objdump -d myos.bin` — disassemble
- `qemu-system-riscv32 -d in_asm -D trace.log` — instruction trace
