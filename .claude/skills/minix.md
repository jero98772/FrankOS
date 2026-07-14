# MINIX Skill

MINIX microkernel concepts and comparisons.

## MINIX Architecture
- **Microkernel** — only IPC, scheduling, and interrupt handling in kernel
- **Servers** — file system, process manager, memory manager run as user-space processes
- **Drivers** — disk, network, TTY run as user-space processes
- **Message passing** — all communication via `send`/`receive`/`sendrecv`

## FrankOS vs MINIX

| Concept | MINIX | FrankOS |
|---------|-------|---------|
| Kernel size | ~10K lines (microkernel) | Monolithic (all in kernel) |
| Driver isolation | User-space processes | Kernel space, compiled in |
| IPC | Message passing | Direct function calls |
| Filesystem | User-space server (`fs`) | FAT32 in kernel + abstraction layer |
| Memory mgmt | User-space server (`mm`) | kmalloc in kernel |
| Process mgmt | User-space server (`pm`) | kernel/scheduler + kernel/process |

## MINIX Lessons for FrankOS
- Simple file system design (MINIX FS) inspired the FAT32 abstraction
- Clean separation between FS logic and block device access
- Process table management patterns
- Shell and command design

## Reference
- MINIX 3 source available at https://github.com/Stichting-MINIX-Research-Project/minix
- Tanenbaum & Woodhull, *Operating Systems: Design and Implementation*
