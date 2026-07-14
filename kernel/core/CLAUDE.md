# kernel/core — Kernel Main & Shell

Entry point and interactive command shell.

## Key Functions
- `kernel_main()` — init all subsystems, then shell loop
- `shell_handle_char(char c)` — line-editing and command dispatch
- Built-in commands: `help`, `clear`, `meminfo`, `ps`, `spawn`, `kill`, `nice`, `yield`, `cd`, `ls`, `cat`, `edit`, `write`, `mkdir`, `poweroff`, `tick`

## Key Types (`kernel.h`)
- `u8`, `u16`, `u32`, `u64` — fixed-width integers
- CSR read/write/set/clear helpers
- `mmio_read32`/`mmio_write32` helpers
- `streq`, `strlen`, `memset`, `memcpy`

## Dependencies
- All other kernel modules (memory, interrupt, scheduler, process, filesystem)
- drivers: screen, keyboard
