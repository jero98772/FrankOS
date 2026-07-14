# Operating Systems Skill

Core OS concepts demonstrated by FrankOS.

## Components of an OS

| Component | FrankOS Module |
|-----------|---------------|
| Boot/startup | `boot/start.S` |
| Memory management | `kernel/memory/` (kmalloc/kfree) |
| Interrupt handling | `kernel/interrupt/` (CLINT timer) |
| Process management | `kernel/process/` (PCB, context) |
| Scheduling | `kernel/scheduler/` (round-robin) |
| File system | `kernel/filesystem/` + `drivers/fat32/` |
| Device drivers | `drivers/*` (UART, VirtIO, PCI) |
| Shell/user interface | `kernel/core/` (kernel_main + shell) |

## OS Concepts Illustrated
- **Preemptive multitasking**: timer interrupt → scheduler → context switch
- **Process states**: NEW → READY → RUNNING → BLOCKED/EXIT
- **Priority scheduling**: higher-priority processes get more CPU time
- **Sleep/wake**: BLOCKED state with timer-based wakeup
- **Interrupt-driven I/O**: UART keyboard polling in main loop
- **Filesystem abstraction**: uniform API over FAT32 block driver
- **First-fit memory allocation**: free-list with coalescing

## Init Order (in kernel_main)
```
screen → memory → interrupts → keyboard → scheduler → filesystem → enable MIE
```

## Where to Add New Features
- **New syscall/service**: add function in appropriate `kernel/*/` subdirectory
- **New driver**: add to `drivers/`, call init from `kernel_main()`
- **New shell command**: add handler in `kernel/core/kernel.cpp` and wire into `shell_handle_char`
- **New filesystem**: add to `drivers/` and extend `kernel/filesystem/` abstraction
