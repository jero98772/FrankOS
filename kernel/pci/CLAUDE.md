# kernel/pci — PCI Configuration Space Access

ECAM (Enhanced Configuration Access Mechanism) for PCI config space on RISC-V virt.

## Key Functions
- `pci_read32(bus, dev, func, offset)` — read 32-bit config word
- `pci_write32(bus, dev, func, offset, val)` — write 32-bit config word
- `pci_find_display(bus, dev, bar0)` — find first display class device

## Implementation Notes
- ECAM base at `0x30000000` (QEMU virt)
- Bus 0, devices 0–31, single function (func=0)

## Dependencies
- `kernel.h` (types)
