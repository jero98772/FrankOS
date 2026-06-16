CROSS    := riscv64-unknown-elf
CC       := $(CROSS)-gcc
CXX      := $(CROSS)-g++
LD       := $(CROSS)-ld
AS       := $(CROSS)-as
QEMU     := qemu-system-riscv32
LIBGCC   := $(shell $(CROSS)-gcc -march=rv32im_zicsr -mabi=ilp32 -print-libgcc-file-name)

CFLAGS  := -march=rv32im_zicsr -mabi=ilp32 -ffreestanding -fno-exceptions -fno-rtti \
           -fno-stack-protector -nostdlib -mno-relax -msmall-data-limit=0 \
           -Wall -Wextra -Wno-unused-parameter -O2 -g -I.

CXXFLAGS := $(CFLAGS) -std=c++17

LDFLAGS := -m elf32lriscv -T linker.ld --nostdlib --no-relax

ASM_SRCS := start.S

CPP_SRCS := kernel.cpp      \
            memory.cpp       \
            interrupt.cpp    \
            scheduler.cpp    \
            process.cpp      \
            proc.cpp         \
            filesystem.cpp   \
            pci.cpp          \
            driver/screen.cpp \
            driver/keyboard.cpp \
            driver/framebuffer.cpp \
            driver/block.cpp \
            driver/fat32.cpp \
            services/python/py_service.cpp

BUILD_DIR := build

ASM_OBJS := $(patsubst %.S, $(BUILD_DIR)/%.o, $(ASM_SRCS))
CPP_OBJS := $(patsubst %.cpp, $(BUILD_DIR)/%.o, $(CPP_SRCS))
OBJS     := $(ASM_OBJS) $(CPP_OBJS)

KERNEL := myos.bin

.PHONY: all run run-gui persist persist-gui clean help

all: $(KERNEL)
	@echo ""
	@echo "Build successful: $(KERNEL)"
	@echo "Run with:  make run       (serial console)"
	@echo "           make run-gui   (graphical window)"

$(KERNEL): $(OBJS) linker.ld
	@echo "[LD]  $@"
	$(LD) $(LDFLAGS) -o $@ $(OBJS) $(LIBGCC)

$(BUILD_DIR)/%.o: %.cpp
	@mkdir -p $(dir $@)
	@echo "[CXX] $<"
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD_DIR)/%.o: %.S
	@mkdir -p $(dir $@)
	@echo "[AS]  $<"
	$(CC) $(CFLAGS) -c $< -o $@

DISK := disk.img

DISK_FILES := services/python/example1.py services/python/example2.py

$(DISK):
	@echo "[DISK] Creating $(DISK)..."
	qemu-img create -f raw $(DISK) 64M > /dev/null 2>&1
	mkfs.fat -F 32 $(DISK) > /dev/null 2>&1
	@echo "[DISK] Copying example files..."
	for f in $(DISK_FILES); do \
		mcopy -i $(DISK) $$f ::/ 2>/dev/null || echo "  (mtools not available, skipping $$f)"; \
	done

run: $(KERNEL) $(DISK)
	@echo "Starting QEMU (RISC-V)... Ctrl+A X to quit"
	$(QEMU) -machine virt -bios none -kernel $(KERNEL) \
			-m 32M                                    \
			-drive file=$(DISK),format=raw,if=none,id=hd0 \
			-device virtio-blk-device,drive=hd0        \
			-nographic

run-gui: $(KERNEL) $(DISK)
	@echo "Starting QEMU (RISC-V) with graphical display..."
	$(QEMU) -machine virt -bios none -kernel $(KERNEL) \
			-m 32M                                     \
			-drive file=$(DISK),format=raw,if=none,id=hd0 \
			-device virtio-blk-device,drive=hd0         \
			-device VGA                                 \
			-serial stdio

run-fresh: $(KERNEL)
	$(QEMU) -machine virt -bios none -kernel $(KERNEL) \
			-m 32M -nographic

clean:
	rm -rf $(BUILD_DIR) $(KERNEL)
	@echo "Clean done."

help:
	@echo "MyOS RISC-V Build System"
	@echo ""
	@echo "Targets:"
	@echo "  make          Build the kernel (myos.bin)"
	@echo "  make run      Run in QEMU (serial console)"
	@echo "  make clean    Remove build artefacts"
	@echo ""
	@echo "Dependencies:"
	@echo "  riscv32-unknown-elf-gcc/g++/ld, qemu-system-riscv32"
