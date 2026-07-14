# QEMU Skill

Running and debugging FrankOS under QEMU.

## Commands
- `make run` — serial console (`-nographic`), Ctrl+A X to quit
- `make run-gui` — graphical VGA window + serial in terminal
- `make run-fresh` — no disk, serial only

## Machine: `-machine virt` (RISC-V)
- RAM: 32 MB (`-m 32M`)
- BIOS: none (`-bios none`)
- Kernel: loaded as ELF (`-kernel myos.bin`)
- UART: NS16550A at `0x10000000`
- CLINT: at `0x02000000`
- PCI ECAM: at `0x30000000`
- VirtIO block: via `virtio-blk-device`

## Debugging
- Add `-s -S` for GDB stub on port 1234
- Or use GDB directly: `gdb myos.bin`, `target remote :1234`
- QEMU monitor: Ctrl+A C (in nographic mode)

## Disk Image
- `disk.img` — 64 MB raw image, FAT32 formatted
- Created with `qemu-img` + `mkfs.fat`
- Attached via `virtio-blk-device`
