OUTPUT_FORMAT(elf64-x86-64)
OUTPUT_ARCH(i386:x86-64)
ENTRY(_start)

PHDRS
{
    text PT_LOAD FLAGS(5);
    data PT_LOAD FLAGS(6);
}

SECTIONS
{
    . = 0x0000008000000000;
    .text ALIGN(4096) :
    {
        KEEP(*(.text.start))
        *(.text .text.*)
        *(.rodata .rodata.*)
    } :text

    .yuanxiangos.manifest ALIGN(4) :
    {
        KEEP(*(.yuanxiangos.manifest))
    } :text

    . = ALIGN(4096);
    .data :
    {
        *(.data .data.*)
        /* Keep the RW PT_LOAD valid even for applications without globals. */
        BYTE(0)
    } :data

    .bss :
    {
        __bss_start = .;
        *(COMMON)
        *(.bss .bss.*)
        __bss_end = .;
    } :data

    /DISCARD/ :
    {
        *(.comment)
        *(.note*)
        *(.eh_frame*)
        *(.gcc_except_table*)
    }
}
