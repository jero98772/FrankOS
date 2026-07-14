# MyOS — Educational Operating System

A complete bare-metal OS written in C++ (with minimal assembly) that boots in QEMU and demonstrates:
bootloader → memory manager → interrupts → keyboard driver → scheduler → processes → filesystem.

---

## Project layout

```
FrankOS/
├── arch/
│   └── linker.ld          Linker script (RISC-V, 0x80000000)
├── boot/
│   └── start.S            RISC-V boot entry, trap handler, context switch
├── kernel/
│   ├── kernel.h/cpp       Shared types, kernel_main(), shell
│   ├── memory.h/cpp       First-fit free-list heap allocator
│   ├── interrupt.h/cpp    CLINT timer + software interrupt handling
│   ├── scheduler.h/cpp    Round-robin preemptive scheduler
│   ├── process.h/cpp      PCB creation, context setup, process_exit
│   ├── filesystem.h/cpp   In-memory filesystem abstraction
│   └── pci.h/cpp          PCI ECAM config space access
├── drivers/
│   ├── screen.h/cpp       UART (NS16550A) + ANSI terminal driver
│   ├── keyboard.h/cpp     UART-based keyboard input
│   ├── framebuffer.h/cpp  PCI framebuffer (640×480×32)
│   ├── font.h             8×8 pixel font bitmap
│   ├── block.h/cpp        VirtIO block device driver
│   └── fat32.h/cpp        FAT32 filesystem driver
├── build/                 Build artifacts
├── Makefile
├── CLAUDE.md
├── LICENSE
└── README.md
```

---

## Step 1 — Install tools

### On Ubuntu / Debian

```bash
sudo apt update
sudo apt install nasm qemu-system-x86 build-essential bison flex \
                 libgmp-dev libmpc-dev libmpfr-dev texinfo wget
```

### Build the i686-elf cross-compiler

You need a cross-compiler that targets bare i686 (no OS).  The OSDev wiki
script below downloads, configures, and installs binutils + GCC.
This takes 10–20 minutes.

```bash
export PREFIX="$HOME/opt/cross"
export TARGET=i686-elf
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
i686-elf-gcc --version   # should print: i686-elf-gcc (GCC) 13.2.0 ...
nasm --version
qemu-system-i386 --version
```

---

## Step 2 — Build

```bash
cd myos
make
```

Expected output:
```
[ASM] multiboot.asm
[CXX] kernel.cpp
[CXX] memory.cpp
[CXX] interrupt.cpp
[CXX] scheduler.cpp
[CXX] process.cpp
[CXX] filesystem.cpp
[CXX] driver/screen.cpp
[CXX] driver/keyboard.cpp
[LD]  myos.bin

Build successful: myos.bin
```

---

## Step 3 — Run

### Option A: VGA window (recommended for first run)

```bash
make run-gui
```

A QEMU window opens showing the 80×25 VGA text screen.  You can type
commands with the keyboard.  Press **Ctrl+C** in the terminal to quit.

### Option B: Headless (serial output to terminal)

```bash
make run
```

VGA output goes to the QEMU window (hidden in this mode — use run-gui).
Press **Ctrl+A** then **X** to quit.

### Option C: Debug with GDB

Terminal 1:
```bash
make debug
```

Terminal 2:
```bash
gdb myos.bin
(gdb) target remote :1234
(gdb) break kernel_main
(gdb) continue
```

---

## Step 4 — Using the shell

Once the OS boots you'll see:
```
===========================================
     MyOS — Educational Kernel v1.0
===========================================
[INIT] Memory manager... OK
[INIT] Interrupts (IDT/PIC)... OK
[INIT] Keyboard driver... OK
[INIT] Scheduler... OK
[INIT] Filesystem... OK

Boot complete. Type 'help' for commands.

myos>
```

### Available commands

| Command       | What it does                                      |
|---------------|---------------------------------------------------|
| `help`        | List all commands                                 |
| `clear`       | Clear the screen                                  |
| `meminfo`     | Show heap usage (total / used / free bytes)       |
| `ps`          | List all processes with state and tick count      |
| `spawn`       | Create a new demo process                         |
| `kill <pid>`  | Terminate a process by PID                        |
| `yield`       | Yield the CPU to the next scheduled process       |
| `ls`          | List root filesystem directory                    |
| `cat <file>`  | Print a file's contents (e.g. `cat /readme.txt`)  |
| `write <file>`| Write "Hello from MyOS!" to a file                |
| `mkdir <dir>` | Create a directory                                |
| `tick`        | Show the number of timer interrupts since boot    |

### Example session

```
myos> meminfo
Heap start : 0x200000
Total bytes: 2097152
Used  bytes: 640
Free  bytes: 2096512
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

myos> spawn
Spawned process 'demo_1' with PID 2

myos> ps
 PID  STATE    TICKS   NAME
----  -------  ------  ----
   2  READY    0tk     demo_1

myos> yield
Yielding...
Back in shell.

myos> ps
 PID  STATE    TICKS   NAME
----  -------  ------  ----
   2  EXIT     5tk     demo_1

myos> write /hello.txt
Wrote 24 bytes

myos> cat /hello.txt
Hello from MyOS kernel!
```

---

## Architecture overview

```
                    ┌─────────────────────────────────┐
                    │         kernel_main()            │
                    │  init order: screen→mem→irq      │
                    │            →kbd→sched→fs         │
                    └─────────┬───────────────┬────────┘
                              │               │
               ┌──────────────▼──┐       ┌───▼──────────────┐
               │  Interrupt sub. │       │  Memory manager  │
               │  IDT 256 gates  │       │  Free-list heap  │
               │  PIC remapping  │       │  kmalloc/kfree   │
               └───┬─────────────┘       └──────────────────┘
                   │
          ┌────────┴──────────┐
          │                   │
    ┌─────▼─────┐       ┌─────▼────────┐
    │ Timer IRQ │       │ Keyboard IRQ │
    │  (IRQ 0)  │       │   (IRQ 1)    │
    └─────┬─────┘       └─────┬────────┘
          │                   │
    ┌─────▼──────────┐  ┌─────▼──────────┐
    │   Scheduler    │  │ Keyboard driver│
    │  Round-robin   │  │ Scancode→ASCII │
    │  PCB + queues  │  └────────────────┘
    └─────┬──────────┘
          │
    ┌─────▼──────────┐
    │    Processes   │
    │  PCB / context │
    │  NEW→READY     │
    │  →RUNNING      │
    │  →BLOCKED/EXIT │
    └────────────────┘
```

---

## Connection to the From-Blinker-to-RISC-V tutorial

This OS mirrors the same "one concept at a time" progression:

| Tutorial step | OS equivalent                                  |
|---------------|------------------------------------------------|
| Step 1 blinky | `screen_putc` writing to VGA buffer directly   |
| Step 3 ROM    | Filesystem inode table (data loaded at init)   |
| Step 4 decode | IDT entry decode in `interrupt.cpp`            |
| Step 5 state  | Scheduler state machine (FETCH/EXECUTE analog) |
| Step 6 ALU    | Memory manager arithmetic in `memory.cpp`      |
| Step 8 jumps  | `context_switch` (EIP manipulation)            |
| Step 11 mem   | Separate Memory module → `memory.cpp`          |
| Step 16 store | `fs_write` storing data into inode data[]      |
| Step 17 MMIO  | VGA framebuffer at 0xB8000 (memory-mapped I/O) |

---

## Troubleshooting

**`i686-elf-gcc: command not found`**
Add `$HOME/opt/cross/bin` to your PATH and retry.

**QEMU window is blank / crashes immediately**
Run `make debug` and attach GDB to see where it faults.

**`make` fails with undefined reference**
Make sure you're using `i686-elf-g++` not the host `g++`.  Check `$(CROSS)` in the Makefile.

**Keyboard not working in QEMU**
Click inside the QEMU window to capture input (or use `-grab-input auto`).
