/* =============================================================================
   linker.ld — MyOS Kernel Linker Script
   =============================================================================
   Kernel physical load address: 0x100000 (1 MB).
   QEMU's -kernel flag (Multiboot) maps the first PT_LOAD segment to this
   address.  The Multiboot header sits at the very beginning of .text, so
   QEMU finds it at offset 0 within the first 8 KB — satisfying the spec.

   Section order:
     .text   — code  (multiboot_header + _start come first via multiboot.o)
     .rodata — read-only data (string literals)
     .data   — initialised globals/statics
     .bss    — uninitialised globals (zero-filled by _start)
   ============================================================================= */

ENTRY(_start)

SECTIONS {
    . = 0x00100000;         /* 1 MB physical load address */

    .text ALIGN(4096) : {
        /* multiboot.o must come first so the magic header is at 0x100000 */
        build/multiboot.o(.text)
        *(.text)
        *(.text.*)
    }

    .rodata ALIGN(4096) : {
        *(.rodata)
        *(.rodata.*)
    }

    .data ALIGN(4096) : {
        *(.data)
        *(.data.*)
    }

    .bss ALIGN(4096) : {
        __bss_start = .;
        *(.bss)
        *(.bss.*)
        *(COMMON)
        __bss_end = .;
    }

    /DISCARD/ : {
        *(.eh_frame)
        *(.comment)
    }
}
