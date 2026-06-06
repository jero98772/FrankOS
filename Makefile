# =============================================================================
# Makefile — MyOS Build System
# =============================================================================
# Targets:
#   make          — build the kernel binary (myos.bin)
#   make run      — build and launch in QEMU (no display, serial console)
#   make run-gui  — build and launch in QEMU with VGA window
#   make clean    — remove all build artefacts
#   make help     — print this message
#
# Tools required:
#   nasm          — assembler  (sudo apt install nasm)
#   i686-elf-gcc  — cross-compiler targeting bare i686 (see README for setup)
#   i686-elf-g++  — C++ cross-compiler
#   i686-elf-ld   — cross-linker
#   qemu-system-i386 — emulator (sudo apt install qemu-system-x86)
#
# Why a cross-compiler?
#   The host GCC targets the host OS (Linux/macOS) and will include headers and
#   startup code that assume an operating system is present.  A cross-compiler
#   targets "none" (no OS) so it won't pull in libc or libgcc assumptions.
# =============================================================================

# ── Tools ─────────────────────────────────────────────────────────────────────
# Cross-compiler prefix. Change to match your toolchain.
# If you used the OSDev wiki GCC cross-compiler tutorial, this is correct.
CROSS   := i686-elf
CC      := $(CROSS)-gcc
CXX     := $(CROSS)-g++
LD      := $(CROSS)-ld
NASM    := nasm
QEMU    := qemu-system-i386

# ── Flags ─────────────────────────────────────────────────────────────────────
# -m32             : generate 32-bit code
# -ffreestanding   : no stdlib, no assumptions about OS environment
# -fno-exceptions  : no C++ exception tables (we don't have stack unwinding)
# -fno-rtti        : no runtime type info (saves space, we don't use it)
# -nostdlib        : don't link against any standard library
# -fno-stack-protector : stack canary requires libc we don't have
# -mno-red-zone    : the "red zone" is an optimization that breaks in interrupt
#                    handlers (the CPU doesn't honour it during IRQs)
# -Wall -Wextra    : enable most warnings
# -O2              : optimise (helps with the naked asm stubs)
CFLAGS  := -m32 -ffreestanding -fno-exceptions -fno-rtti \
           -fno-stack-protector -mno-red-zone \
           -Wall -Wextra -Wno-unused-parameter \
           -O2 -g

CXXFLAGS := $(CFLAGS) -std=c++17

NASMFLAGS := -f elf32

LDFLAGS := -m elf_i386 -T linker.ld --nostdlib

# ── Source files ──────────────────────────────────────────────────────────────
ASM_SRCS := multiboot.asm

CPP_SRCS := kernel.cpp      \
            memory.cpp       \
            interrupt.cpp    \
            scheduler.cpp    \
            process.cpp      \
            filesystem.cpp   \
            driver/screen.cpp \
            driver/keyboard.cpp

# ── Object files ──────────────────────────────────────────────────────────────
BUILD_DIR := build

ASM_OBJS := $(patsubst %.asm, $(BUILD_DIR)/%.o, $(ASM_SRCS))
CPP_OBJS := $(patsubst %.cpp, $(BUILD_DIR)/%.o, $(CPP_SRCS))
OBJS     := $(ASM_OBJS) $(CPP_OBJS)

# ── Output ────────────────────────────────────────────────────────────────────
KERNEL := myos.bin

# ── Default target ────────────────────────────────────────────────────────────
.PHONY: all run run-gui clean help

all: $(KERNEL)
	@echo ""
	@echo "Build successful: $(KERNEL)"
	@echo "Run with:  make run       (headless serial console)"
	@echo "       or: make run-gui   (VGA window)"

# ── Link ──────────────────────────────────────────────────────────────────────
$(KERNEL): $(OBJS) linker.ld
	@echo "[LD]  $@"
	$(LD) $(LDFLAGS) -o $@ $(OBJS)

# ── Compile C++ sources ───────────────────────────────────────────────────────
$(BUILD_DIR)/%.o: %.cpp
	@mkdir -p $(dir $@)
	@echo "[CXX] $<"
	$(CXX) $(CXXFLAGS) -c $< -o $@

# ── Assemble NASM sources ─────────────────────────────────────────────────────
$(BUILD_DIR)/%.o: %.asm
	@mkdir -p $(dir $@)
	@echo "[ASM] $<"
	$(NASM) $(NASMFLAGS) $< -o $@

# ── Run in QEMU (headless — output on terminal via serial) ────────────────────
# -nographic    : no separate window; serial port output goes to stdout
# -serial stdio : connect UART0 to stdin/stdout of the terminal
# -kernel       : load our ELF binary via Multiboot (no disk needed)
# Press Ctrl+A then X to exit QEMU in -nographic mode
run: $(KERNEL)
	@echo "Starting QEMU... (Ctrl+A X to quit)"
	@echo "NOTE: VGA output goes to the QEMU window (use make run-gui to see it)"
	$(QEMU) -kernel $(KERNEL) \
	        -serial stdio     \
	        -m 32M            \
	        -nographic

# ── Run in QEMU with a VGA window ─────────────────────────────────────────────
# This shows the 80×25 VGA text mode screen in a separate window.
# Keyboard input works normally.  Use Ctrl+C in the terminal to quit.
run-gui: $(KERNEL)
	@echo "Starting QEMU with VGA window..."
	$(QEMU) -kernel $(KERNEL) \
	        -serial stdio     \
	        -m 32M            \
	        -vga std

# ── Debug in QEMU + GDB ───────────────────────────────────────────────────────
# In one terminal: make debug
# In another:      gdb myos.bin
#                  (gdb) target remote :1234
#                  (gdb) continue
debug: $(KERNEL)
	$(QEMU) -kernel $(KERNEL) \
	        -m 32M            \
	        -vga std          \
	        -s -S

# ── Clean ─────────────────────────────────────────────────────────────────────
clean:
	rm -rf $(BUILD_DIR) $(KERNEL)
	@echo "Clean done."

# ── Help ──────────────────────────────────────────────────────────────────────
help:
	@echo "MyOS Build System"
	@echo ""
	@echo "Targets:"
	@echo "  make          Build the kernel (myos.bin)"
	@echo "  make run      Run headless in QEMU (serial to terminal)"
	@echo "  make run-gui  Run with VGA window in QEMU"
	@echo "  make debug    Run with GDB stub (port 1234)"
	@echo "  make clean    Remove build artefacts"
	@echo ""
	@echo "Dependencies:"
	@echo "  nasm, i686-elf-gcc/g++/ld, qemu-system-i386"
