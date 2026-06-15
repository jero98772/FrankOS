OUTPUT_ARCH(riscv)
ENTRY(_start)

SECTIONS {
    . = 0x80000000;

    .text ALIGN(4096) : {
        *(.text.init)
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
        *(.sdata)
        *(.sdata.*)
    }

    .bss ALIGN(4096) : {
        __bss_start = .;
        *(.bss)
        *(.bss.*)
        *(COMMON)
        . = ALIGN(4);
        __bss_end = .;
    }

    .sbss ALIGN(4) : {
        __sbss_start = .;
        *(.sbss)
        *(.sbss.*)
        . = ALIGN(4);
        __sbss_end = .;
    }

    __global_pointer$ = __bss_start + 0x800;

    /DISCARD/ : {
        *(.eh_frame)
        *(.comment)
    }
}
