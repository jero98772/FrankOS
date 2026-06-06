; =============================================================================
; multiboot.asm — Multiboot 1 Header + Entry Point
; =============================================================================
; Fix for: "Error loading uncompressed kernel without PVH ELF Note"
;
; Modern QEMU (>= 7.x) needs the Multiboot header to be in the very first
; PT_LOAD segment that begins at the kernel load address (0x100000).
; The fix: merge .multiboot INTO .text so the magic triple
; (0x1BADB002, flags, checksum) appears at the very start of the ELF
; text segment.  The linker script puts .text at 0x100000, so QEMU finds
; the header within the required first 8 KB.
; =============================================================================

BITS 32

; ── Multiboot 1 magic numbers ─────────────────────────────────────────────────
MULTIBOOT_MAGIC    EQU 0x1BADB002
MULTIBOOT_FLAGS    EQU 0x00000003    ; align modules on 4 KB + memory map
MULTIBOOT_CHECKSUM EQU (-(MULTIBOOT_MAGIC + MULTIBOOT_FLAGS)) & 0xFFFFFFFF

; ── Kernel stack (in .bss — zero-init, not stored in the binary) ──────────────
section .bss
align 16
stack_bottom:
    resb 16384          ; 16 KB kernel stack
stack_top:

; ── Text section: Multiboot header FIRST, then _start ─────────────────────────
; The header must be 32-bit aligned and within the first 8192 bytes of the file.
; Placing it at the very top of .text guarantees this.
section .text
align 4

; Multiboot header (12 bytes, must come before any executable code)
multiboot_header:
    dd MULTIBOOT_MAGIC
    dd MULTIBOOT_FLAGS
    dd MULTIBOOT_CHECKSUM

global _start
extern kernel_main

_start:
    ; GRUB/QEMU leaves the stack pointer in an undefined location.
    ; Point it at our own 16 KB stack (grows downward from stack_top).
    mov esp, stack_top

    ; Zero-initialise .bss.  The linker script exports __bss_start / __bss_end.
    ; We use rep stosd (stores EAX in 4-byte chunks) so ECX is byte_count / 4.
    extern __bss_start
    extern __bss_end
    mov   edi, __bss_start
    mov   ecx, __bss_end
    sub   ecx, edi
    shr   ecx, 2            ; divide by 4 (stosd works in dwords)
    xor   eax, eax
    rep   stosd

    ; Call the C++ kernel.  kernel_main() must never return.
    call  kernel_main

    ; Safety net: if kernel_main somehow returns, halt forever.
    cli
.hang:
    hlt
    jmp .hang