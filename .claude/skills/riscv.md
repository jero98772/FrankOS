# RISC-V Skill

RISC-V 32-bit (RV32IM) specifics for FrankOS.

## Architecture
- **Base**: RV32I (32-bit integer)
- **Extensions**: M (multiply/divide), Zicsr (CSR instructions)
- **ABI**: ilp32 (int=32, long=32, pointer=32)
- **Machine mode** (no S/U mode used)

## Key CSRs
| CSR  | Name     | Purpose                        |
|------|----------|--------------------------------|
| 0x300 | mstatus | Machine status (MIE bit 3)     |
| 0x304 | mie     | Machine interrupt enable       |
| 0x305 | mtvec   | Trap vector base address       |
| 0x340 | mscratch| Machine scratch register       |
| 0x341 | mepc    | Exception program counter      |
| 0x342 | mcause  | Exception cause                |

## CLINT (Core Local Interruptor)
- `mtime` at `0x0200BFF8` (64-bit)
- `mtimecmp` at `0x02004000` (64-bit)
- Timer interrupt: `mcause` = 0x80000007 (M mode timer)

## Trap Handling
- All traps go to machine mode
- `mtvec` is set to `trap_vector` in `start.S`
- `mstatus.MIE` is re-enabled after `mret`
- Only timer interrupts (`MTIE`) are enabled via `mie`

## Calling Convention
- `a0-a7`: argument/return registers
- `ra`: return address
- `sp`: stack pointer (grows downward)
- `s0-s11`: callee-saved
- `t0-t6`: caller-saved
