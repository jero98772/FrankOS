# Hardware Design Skill

Principles for bare-metal hardware interaction in FrankOS.

## Memory-Mapped I/O
- Hardware registers are accessed via fixed physical addresses
- Always use `volatile` to prevent compiler optimizations
- Use `mmio_read32`/`mmio_write32` helpers from `kernel.h`
- Example: UART at `0x10000000`

## Device Initialization Pattern
1. Probe device (check vendor/device ID magic numbers)
2. Reset device to known state
3. Configure features/queues
4. Set up interrupt handler (if interrupt-driven)
5. Mark device as ready

## Driver Interface Convention
- `device_init()` — probe and initialize
- `device_read()` — read data from device
- `device_write()` — write data to device
- Return `-1` on error, `0` on success

## Interrupt Handling
- One handler per IRQ line via `irq_register_handler`
- Handler runs in machine mode with interrupts disabled
- Keep handlers short — set a flag, let main loop process
- Send EOI (if applicable) at end of handler

## PCI (ECAM)
- 32-bit config space at `0x30000000`
- Address = base + (bus<<20) + (dev<<15) + (func<<12) + offset
- Use `pci_read32`/`pci_write32` from `kernel/pci/`
