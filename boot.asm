; =============================================================================
; boot.asm — Stage 1 Bootloader
; =============================================================================
; This is the ONLY assembly file in MyOS. It handles the low-level CPU setup
; that cannot be done in C++:
;   1. BIOS loads us at physical address 0x7C00 in 16-bit real mode
;   2. We set up the Global Descriptor Table (GDT) for memory segmentation
;   3. We switch the CPU into 32-bit protected mode
;   4. We load the kernel from disk sectors into memory
;   5. We jump to the kernel's C++ entry point
;
; QEMU target: qemu-system-i386 -kernel myos.bin   (uses multiboot)
; =============================================================================

BITS 16                         ; Start in 16-bit real mode
ORG  0x7C00                     ; BIOS loads us here

; ─── Entry point ─────────────────────────────────────────────────────────────
start:
    ; Clear segment registers — BIOS may have left garbage
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7C00              ; Stack grows downward from 0x7C00

    ; Save the boot drive number (BIOS passes it in DL)
    mov [boot_drive], dl

    ; Print boot message via BIOS INT 10h teletype
    mov si, msg_boot
    call print_string_real

    ; ── Load the kernel from disk ─────────────────────────────────────────────
    ; We'll load KERNEL_SECTORS 512-byte sectors starting at LBA sector 1
    ; (sector 0 is this bootloader) into physical address KERNEL_LOAD_ADDR.
    ; We use INT 13h BIOS disk services (CHS mode for simplicity).
    mov ax, KERNEL_LOAD_SEG     ; Destination segment
    mov es, ax
    mov bx, 0                   ; Destination offset (ES:BX = KERNEL_LOAD_SEG:0)

    mov ah, 0x02                ; INT 13h function: Read sectors
    mov al, KERNEL_SECTORS      ; Number of sectors to read
    mov ch, 0                   ; Cylinder 0
    mov cl, 2                   ; Start at sector 2 (sector 1 is this bootloader)
    mov dh, 0                   ; Head 0
    mov dl, [boot_drive]        ; Drive number

    int 0x13                    ; Call BIOS disk service
    jc  disk_error              ; CF set on error

    ; ── Set up the Global Descriptor Table ───────────────────────────────────
    lgdt [gdt_descriptor]       ; Load GDT register

    ; ── Enter Protected Mode ──────────────────────────────────────────────────
    ; Set bit 0 (PE = Protection Enable) of CR0
    mov eax, cr0
    or  eax, 1
    mov cr0, eax

    ; Far jump to flush the instruction pipeline and load CS with our
    ; 32-bit code segment selector (0x08 = first GDT entry after null)
    jmp CODE_SEG:protected_mode_start

; ─── Helper: print null-terminated string in real mode ───────────────────────
print_string_real:
    mov ah, 0x0E                ; BIOS teletype function
.loop:
    lodsb                       ; Load next byte from [si] into AL
    test al, al                 ; Check for null terminator
    jz   .done
    int  0x10                   ; Print character
    jmp  .loop
.done:
    ret

; ─── Disk error handler ───────────────────────────────────────────────────────
disk_error:
    mov si, msg_disk_err
    call print_string_real
    hlt                         ; Halt — nothing we can do

; ─── Data ─────────────────────────────────────────────────────────────────────
msg_boot:     db 'MyOS Bootloader v1.0', 0x0D, 0x0A, 0
msg_disk_err: db 'DISK ERROR!', 0x0D, 0x0A, 0
boot_drive:   db 0

KERNEL_LOAD_SEG  EQU 0x1000    ; Segment where kernel is loaded (0x10000 physical)
KERNEL_SECTORS   EQU 64        ; Load 64 sectors = 32KB for the kernel

; ─── Global Descriptor Table (GDT) ───────────────────────────────────────────
; The GDT defines memory segments. We create three entries:
;   0x00 — Null descriptor (required by CPU spec)
;   0x08 — 32-bit Code segment: base=0, limit=4GB, executable, ring 0
;   0x10 — 32-bit Data segment: base=0, limit=4GB, writable,   ring 0
;
; With base=0 and limit=4GB for both, we get a "flat" memory model where
; logical addresses equal physical addresses — simplest possible setup.

gdt_start:

; Null descriptor — 8 bytes of zeros
gdt_null:
    dd 0x0
    dd 0x0

; Code segment descriptor
; Bits [15:0]  = Limit[15:0]     = 0xFFFF
; Bits [39:16] = Base[23:0]      = 0x000000
; Bit  [40]    = Accessed         = 0
; Bit  [41]    = Readable         = 1 (code: read allowed)
; Bit  [42]    = Conforming       = 0
; Bit  [43]    = Executable       = 1
; Bit  [44]    = Descriptor type  = 1 (not system)
; Bits [46:45] = DPL              = 00 (ring 0)
; Bit  [47]    = Present          = 1
; Bits [51:48] = Limit[19:16]    = 0xF
; Bit  [52]    = AVL              = 0
; Bit  [53]    = 64-bit mode      = 0
; Bit  [54]    = 32-bit default   = 1
; Bit  [55]    = Granularity      = 1 (limit in 4KB pages)
; Bits [63:56] = Base[31:24]     = 0x00
gdt_code:
    dw 0xFFFF       ; Limit (bits 0-15)
    dw 0x0000       ; Base  (bits 0-15)
    db 0x00         ; Base  (bits 16-23)
    db 10011010b    ; Access byte: Present=1, DPL=00, S=1, Type=1010 (exec/read)
    db 11001111b    ; Flags+Limit: G=1, D=1, L=0, AVL=0, Limit[19:16]=1111
    db 0x00         ; Base  (bits 24-31)

; Data segment descriptor (same as code but Type=0010 = read/write)
gdt_data:
    dw 0xFFFF
    dw 0x0000
    db 0x00
    db 10010010b    ; Access byte: Present=1, DPL=00, S=1, Type=0010 (read/write)
    db 11001111b
    db 0x00

gdt_end:

; GDT descriptor structure loaded by LGDT instruction
gdt_descriptor:
    dw gdt_end - gdt_start - 1 ; Size of GDT minus 1 (in bytes)
    dd gdt_start                ; Linear address of GDT

CODE_SEG EQU gdt_code - gdt_start  ; = 0x08
DATA_SEG EQU gdt_data - gdt_start  ; = 0x10

; ─── 32-bit Protected Mode Entry Point ────────────────────────────────────────
BITS 32
protected_mode_start:
    ; Update all data segment registers to the data segment selector
    mov ax, DATA_SEG
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov esp, 0x90000            ; Move stack to high memory (safe area)

    ; Jump to the kernel loaded at 0x10000
    ; (KERNEL_LOAD_SEG << 4 = 0x1000 << 4 = 0x10000)
    call 0x10000

    ; If the kernel ever returns (it shouldn't), halt
    cli
    hlt

; ─── Boot signature ───────────────────────────────────────────────────────────
; Pad to 510 bytes, then write the 0xAA55 BIOS boot signature
times 510 - ($ - $$) db 0
dw 0xAA55
