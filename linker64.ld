OUTPUT_FORMAT(elf64-x86-64)
OUTPUT_ARCH(i386:x86-64)
ENTRY(_start)

SECTIONS
{
    . = 1M;
    __kernel_start = .;
    .multiboot2 ALIGN(8) : { KEEP(*(.multiboot2)) }
    .text ALIGN(4096) : {
        __text_start = .;
        *(.text .text.*)
        . = ALIGN(4096);
        __text_end = .;
    }
    .rodata ALIGN(4096) : {
        __rodata_start = .;
        *(.rodata .rodata.*)
        . = ALIGN(4096);
        __rodata_end = .;
    }
    .data ALIGN(4096) : { *(.data .data.*) }
    .bss ALIGN(4096) : { *(COMMON) *(.bss .bss.*) }
    . = ALIGN(4096);
    __kernel_end = .;
    __bootstrap_end = .;
    ASSERT(__bootstrap_end < 0x80000000, "Bootstrap must remain within the signed 32-bit relocation range")
    ASSERT(SIZEOF(.multiboot2) <= 32768, "Invalid Multiboot2 header size")
    /DISCARD/ : { *(.eh_frame*) *(.comment) *(.note*) }
}
