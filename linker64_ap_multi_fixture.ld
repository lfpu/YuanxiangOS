OUTPUT_FORMAT(elf64-x86-64)
OUTPUT_ARCH(i386:x86-64)
ENTRY(_start)

/* Dedicated seven-page BIOS QEMU acceptance layout. Never deploy. */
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
    . = 0x101000;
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

    .ap_boot_page 0x70000 : AT(0x70000) {
        __ap_boot_page_start = .;
        KEEP(*(.ap_boot_page))
        __ap_boot_page_end = .;
    } :ap_boot

    ASSERT(__bootstrap_end < 0x80000000, "Bootstrap relocation limit exceeded")
    ASSERT(SIZEOF(.multiboot2) <= 32768, "Invalid Multiboot2 header size")
    ASSERT(ADDR(.ap_boot_page) == 0x70000, "Invalid multi-AP startup base")
    ASSERT(SIZEOF(.ap_boot_page) == 28672, "Multi-AP loader region must contain seven complete pages")
    ASSERT(__ap_boot_page_end == 0x77000, "Invalid multi-AP startup region end")
    ASSERT((ADDR(.ap_boot_page) & 0xFFF) == 0, "AP boot page alignment invalid")
    /DISCARD/ : { *(.eh_frame*) *(.comment) *(.note*) }
}
