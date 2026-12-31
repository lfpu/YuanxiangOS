OUTPUT_FORMAT(elf64-x86-64)
OUTPUT_ARCH(i386:x86-64)
ENTRY(_start)

/* Dedicated BIOS QEMU acceptance layout. Never use for production. */
PHDRS
{
    header PT_LOAD FLAGS(4);
    text PT_LOAD FLAGS(5);
    rodata PT_LOAD FLAGS(4);
    data PT_LOAD FLAGS(6);
    ap_boot PT_LOAD FLAGS(6);
    stack PT_GNU_STACK FLAGS(6);
}

SECTIONS
{
    . = 1M;
    __kernel_start = .;
    .multiboot2 ALIGN(8) : { KEEP(*(.multiboot2)) } :header
    .text ALIGN(4096) : {
        __text_start = .;
        *(.text .text.*)
        . = ALIGN(4096);
        __text_end = .;
    } :text
    .rodata ALIGN(4096) : {
        __rodata_start = .;
        *(.rodata .rodata.*)
        . = ALIGN(4096);
        __rodata_end = .;
    } :rodata
    .data ALIGN(4096) : { *(.data .data.*) } :data
    .bss ALIGN(4096) : { *(COMMON) *(.bss .bss.*) } :data
    . = ALIGN(4096);
    __kernel_end = .;
    __bootstrap_end = .;

    /* Explicitly loaded page, outside ordinary kernel and heap ranges.
       A complete initialized page proves loader delivery in the fixture.
       Runtime checks must still validate firmware RAM and all exclusions. */
    .ap_boot_page 0x70000 : AT(0x70000) {
        __ap_boot_page_start = .;
        KEEP(*(.ap_boot_page))
        __ap_boot_page_end = .;
    } :ap_boot

    ASSERT(__bootstrap_end < 0x80000000, "Bootstrap relocation limit exceeded")
    ASSERT(SIZEOF(.multiboot2) <= 32768, "Invalid Multiboot2 header size")
    ASSERT(ADDR(.ap_boot_page) == 0x70000, "Invalid AP boot page address")
    ASSERT(SIZEOF(.ap_boot_page) == 4096, "AP boot page must occupy exactly one page")
    ASSERT((ADDR(.ap_boot_page) & 0xFFF) == 0, "AP boot page alignment invalid")
    ASSERT(__ap_boot_page_end <= 0xA0000, "AP boot page exceeds low RAM")
    /DISCARD/ : { *(.eh_frame*) *(.comment) *(.note*) }
}
