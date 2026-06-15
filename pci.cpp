#include "pci.h"

#define PCI_ECAM_BASE 0x30000000

u32 pci_read32(u8 bus, u8 dev, u8 func, u8 offset) {
    u32 addr = PCI_ECAM_BASE + ((u32)bus << 20) + ((u32)dev << 15) + ((u32)func << 12) + (offset & 0xFC);
    return *(volatile u32*)addr;
}

void pci_write32(u8 bus, u8 dev, u8 func, u8 offset, u32 val) {
    u32 addr = PCI_ECAM_BASE + ((u32)bus << 20) + ((u32)dev << 15) + ((u32)func << 12) + (offset & 0xFC);
    *(volatile u32*)addr = val;
}

int pci_find_display(u8* out_bus, u8* out_dev, u32* out_bar0) {
    for (u8 dev = 0; dev < 32; dev++) {
        u32 id = pci_read32(0, dev, 0, 0);
        if (id == 0 || id == 0xFFFFFFFF) continue;

        u32 class_rev = pci_read32(0, dev, 0, 0x08);
        u8 cls = (class_rev >> 24) & 0xFF;

        if (cls == 0x03) {
            *out_bus = 0;
            *out_dev = dev;
            *out_bar0 = pci_read32(0, dev, 0, 0x10);
            return 0;
        }
    }
    return -1;
}
