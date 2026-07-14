# Assembly Skill

RISC-V assembly for FrankOS's `boot/start.S`.

## Conventions
- `.section .text.init` for boot entry
- `_start` is the global entry point (set by linker)
- `mret` returns from machine-mode traps
- Use `ecall` for environment calls, `ebreak` for debug
- Registers: `a0-a7` (args), `ra` (return), `sp` (stack), `gp` (global pointer)
- Stack grows downward; 16 KB reserved in `.bss` (`__stack_bottom`/`__stack_top`)

## Trap Handling
- Save caller-saved regs + `mepc` on stack, call `handle_trap(mcause, mepc)`
- Restore `mepc` via `csrw mepc`, then `mret`

## Context Switch (`context_switch_asm`)
- Save callee-saved regs (`ra`, `sp`, `gp`, `tp`, `s0-s11`) to `from->context`
- Restore from `to->context`
- `ret` jumps to restored `ra`

## Linking
- Must use `riscv64-unknown-elf-as` (32-bit via `-march=rv32im_zicsr`)
- Symbols exported with `.global` for C++ linkage (`extern "C"`)
