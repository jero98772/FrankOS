# MyOS — RISC-V Educational Operating System

A bare-metal RISC-V (RV32IM) kernel that boots in QEMU and demonstrates:
bootloader → memory manager → interrupts → keyboard/screen I/O → scheduler → processes → FAT32 filesystem.

---

## Project layout

```
myos/
├── start.S           RISC-V assembly entry: BSS zero, trap vector, context-switch, trampoline
├── linker.ld         Linker script: places kernel at 0x80000000 (QEMU virt DRAM)
├── Makefile
│
├── kernel.h          Shared types, constants, MMIO/CSR helpers
├── kernel.cpp        kernel_main(), panic(), shell command implementations
├── memory.h / .cpp   First-fit free-list heap allocator (kmalloc/kfree)
├── interrupt.h / .cpp CLINT timer interrupt + trap handler
├── scheduler.h / .cpp Priority-based round-robin scheduler (sleep, nice)
├── process.h / .cpp  PCB creation, RISC-V context setup, process_exit
├── filesystem.h / .cpp FAT32 VFS layer (read/write/mkdir/ls/cd)
├── pci.h / .cpp      PCI ECAM config space access (QEMU virt at 0x30000000)
│
└── driver/
    ├── screen.h / .cpp    NS16550A UART + ANSI escape sequences + framebuffer fallback
    ├── keyboard.h / .cpp  Serial input via UART (polling)
    ├── framebuffer.h/.cpp 640×480×32 PCI framebuffer with 8×8 font
    ├── block.h / .cpp     virtio-blk MMIO driver
    ├── fat32.h / .cpp     FAT32 filesystem driver (cluster chain, directory entries)
    └── font.h             8×8 bitmap font data (ASCII 32-126)
```

---

## Step 1 — Install tools

### On Ubuntu / Debian

```bash
sudo apt update
sudo apt install qemu-system-riscv32 build-essential
```

### Build the riscv64-unknown-elf cross-compiler

You need a bare-metal RISC-V GCC toolchain.  The OSDev-style script below
downloads, configures, and installs binutils + GCC.  This takes 10–20 minutes.

```bash
export PREFIX="$HOME/opt/cross"
export TARGET=riscv64-unknown-elf
export PATH="$PREFIX/bin:$PATH"
mkdir -p $PREFIX

# ── Binutils 2.41 ──────────────────────────────────────────────────────
cd /tmp
wget https://ftp.gnu.org/gnu/binutils/binutils-2.41.tar.gz
tar xf binutils-2.41.tar.gz
mkdir binutils-build && cd binutils-build
../binutils-2.41/configure --target=$TARGET --prefix=$PREFIX \
    --with-sysroot --disable-nls --disable-werror
make -j$(nproc)
make install

# ── GCC 13.2 ────────────────────────────────────────────────────────────
cd /tmp
wget https://ftp.gnu.org/gnu/gcc/gcc-13.2.0/gcc-13.2.0.tar.gz
tar xf gcc-13.2.0.tar.gz
mkdir gcc-build && cd gcc-build
../gcc-13.2.0/configure --target=$TARGET --prefix=$PREFIX \
    --disable-nls --enable-languages=c,c++ --without-headers
make -j$(nproc) all-gcc all-target-libgcc
make install-gcc install-target-libgcc
```

Add the cross-compiler to your PATH permanently:
```bash
echo 'export PATH="$HOME/opt/cross/bin:$PATH"' >> ~/.bashrc
source ~/.bashrc
```

Verify:
```bash
riscv64-unknown-elf-gcc --version   # should print: riscv64-unknown-elf-gcc (GCC) 13.2.0 ...
qemu-system-riscv32 --version
```

---

## Step 2 — Build

```bash
cd myos
make
```

Expected output:
```
[AS]  start.S
[CXX] kernel.cpp
[CXX] memory.cpp
[CXX] interrupt.cpp
[CXX] scheduler.cpp
[CXX] process.cpp
[CXX] filesystem.cpp
[CXX] pci.cpp
[CXX] driver/screen.cpp
[CXX] driver/keyboard.cpp
[CXX] driver/framebuffer.cpp
[CXX] driver/block.cpp
[CXX] driver/fat32.cpp
[LD]  myos.bin

Build successful: myos.bin
Run with:  make run       (serial console)
           make run-gui   (graphical window)
```

---

## Step 3 — Run

### Option A: Serial console (recommended)

```bash
make run
```

QEMU outputs the serial console (UART at 0x10000000) directly to your
terminal.  Press **Ctrl+A** then **X** to quit.

### Option B: Graphical window with VGA + serial

```bash
make run-gui
```

Opens a QEMU window with a 640×480 framebuffer.  Serial output is also
displayed in your terminal.

### Option C: Headless (fresh disk, no block device)

```bash
make run-fresh
```

Boots without a disk image — the filesystem will report "no block device".

---

## Step 4 — Using the shell

Once the OS boots you'll see:
```
===========================================
     MyOS — RISC-V Kernel v1.0
===========================================
[INIT] Memory manager... OK
[INIT] Interrupts (CLINT)... OK
[INIT] Keyboard driver... OK
[INIT] Scheduler... OK
[INIT] Filesystem... FAT32 ready

Boot complete. Type 'help' for commands.

myos>
```

### Available commands

| Command            | What it does                                          |
|--------------------|-------------------------------------------------------|
| `help`             | List all commands                                     |
| `clear`            | Clear the screen (ANSI + framebuffer)                 |
| `meminfo`          | Show heap usage (total / used / free bytes)           |
| `ps`               | List all processes (PID, state, priority, ticks, name)|
| `spawn [type]`     | Spawn a demo process (counter, beacon, sleeper, all)  |
| `kill <pid>`       | Terminate a process by PID                            |
| `nice <pid> <pri>` | Set process priority (1–20)                           |
| `yield`            | Yield the CPU to the next scheduled process           |
| `cd [dir]`         | Change current directory (default: /)                 |
| `ls [dir]`         | List directory contents (default: .)                  |
| `cat <file>`       | Print a file's contents                               |
| `edit <file>`      | Simple line editor (Ctrl+S save, Ctrl+Q cancel)       |
| `write <file>`     | Write "Hello from MyOS kernel!" to a file             |
| `mkdir <dir>`      | Create a directory                                    |
| `poweroff`         | Shut down the system                                  |
| `tick`             | Show the number of timer interrupts since boot        |

### Example session

```
myos> meminfo
Heap start : 0x80200000
Total bytes: 6291456
Used  bytes: 640
Free  bytes: 6290816
Num blocks : 3

myos> ls
Type  Name
----  ----
file  readme.txt  (359 bytes)
file  motd  (33 bytes)
dir   etc

myos> cat /readme.txt
Welcome to MyOS!
...

myos> spawn all
Spawned 'counter' PID 2 pri 10
Spawned 'beacon' PID 3 pri 12
Spawned 'sleeper' PID 4 pri 8
[sleeper 0: Zzz... ]
[counter: 0]
B.[counter: 1]
[sleeper 0: awake!]
...

myos> ps
 PID  STATE    PRI  TICKS   NAME
----  -------  ---  ------  ----
   2  READY     10      13  counter
   3  READY     12      12  beacon
   4  BLOCKED    8       2  sleeper

myos> nice 2 15
PID 2 priority set to 15

myos> kill 2
Killed PID 2

myos> cd /etc
/etc

myos> mkdir /docs
Directory created.

myos> write /hello.txt
Wrote 24 bytes

myos> cat /hello.txt
Hello from MyOS kernel!

myos> poweroff
Powering off...
```

---

## Architecture overview

```
                    ┌──────────────────────────────────┐
                    │         kernel_main()             │
                    │  init order: screen→mem→irq       │
                    │            →kbd→sched→fs          │
                    └────────┬──────────────┬───────────┘
                             │              │
              ┌──────────────▼──┐       ┌───▼───────────────┐
              │  Machine trap   │       │  Memory manager   │
              │  handler        │       │  Free-list heap   │
              │  (CLINT timer)  │       │  kmalloc/kfree    │
              └───┬─────────────┘       └───────────────────┘
                  │
         ┌────────┴──────────┐
         │                   │
   ┌─────▼─────┐       ┌─────▼────────┐
   │ Timer IRQ │       │ Keyboard IRQ │
   │ (mtime)   │       │ (UART poll)  │
   └─────┬─────┘       └──────────────┘
         │
   ┌─────▼──────────┐
   │   Scheduler    │
   │ Priority RR    │
   │ sleep / nice   │
   │ Shell context  │
   └─────┬──────────┘
         │
   ┌─────▼──────────┐
   │   Processes    │
   │ PCB / context  │
   │ RISC-V regs    │
   │ NEW→READY      │
   │ →RUNNING       │
   │ →BLOCKED/EXIT  │
   └────────────────┘

      ┌────────────────────┐
      │   FAT32 on virtio  │
      │   Block driver     │
      │   PCI ECAM config  │
      └────────────────────┘
```

---

## Internal details

### Boot sequence (`start.S`)

1. Write `.` to UART (early signal)
2. Zero `.bss` and `.sbss` sections
3. Set stack pointer (16 KB in BSS)
4. Set global pointer (`__global_pointer$`)
5. Set `mtvec` to `trap_vector` (machine-mode trap handler)
6. Enable machine timer interrupts (`mie.MTIE`)
7. Call `kernel_main()`

### Trap handling

All traps enter `trap_vector` in assembly, which saves caller-saved
registers (ra, t0–t6, a0–a7) and `mepc` on the stack, calls the C
handler `handle_trap()`, restores registers, and `mret`s.

### Context switching

`context_switch_asm(a0=from, a1=to)` saves/restores callee-saved
registers (ra, sp, gp, tp, s0–s11) — 64 bytes per context.  When a
process runs for the first time, `ra` points to
`process_start_trampoline`, which pops the entry function, calls it,
and on return jumps to `process_exit`.

### Scheduler

Priority-based round-robin with a configurable quantum (10 ticks).
The scheduler picks the highest-priority READY process first; among
equal priorities it round-robins.  The `sleep` system call blocks a
process for a given number of timer ticks.  The shell runs in its own
context (`scheduler_register_shell`) so it can be preempted like any
other process.

### FAT32

The disk is a FAT32 partition on a virtio-blk device.  The driver parses
the MBR, VBR (BPB), and walks cluster chains.  It supports read, write,
mkdir, and delete via the standard 8.3 short-name convention.

### Display

Primary output is via the NS16550A UART at 0x10000000 using ANSI escape
codes for colors and cursor control.  If a PCI display device is found
(VGA-compatible, class 0x03), a 640×480×32 framebuffer is initialised
as a secondary display.

---

## Troubleshooting

**`riscv64-unknown-elf-gcc: command not found`**
Add `$HOME/opt/cross/bin` to your PATH and retry.

**QEMU window is blank / crashes immediately**
Make sure you're using `qemu-system-riscv32` (not `qemu-system-i386`).

**`make` fails**  Check that `$(CROSS)` in the Makefile resolves to
`riscv64-unknown-elf-` and that the tools are installed.

**Keyboard not working**  The keyboard reads from the UART serial port.
In `-nographic` mode, your terminal input is fed directly to the UART.
In GUI mode, click the QEMU window and type — serial input is still
routed through the terminal.
