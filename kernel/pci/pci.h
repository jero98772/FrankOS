#pragma once
#include "kernel.h"

u32 pci_read32(u8 bus, u8 dev, u8 func, u8 offset);
void pci_write32(u8 bus, u8 dev, u8 func, u8 offset, u32 val);
int pci_find_display(u8* out_bus, u8* out_dev, u32* out_bar0);
