; YuanxiangOS production Multiboot2 AMD64 bootstrap.
; Enter native Long Mode before invoking the C++ kernel.
BITS 32

section .multiboot2 align=8
header_start:
    dd 0xE85250D6
    dd 0
    dd header_end - header_start
    dd -(0xE85250D6 + (header_end - header_start))
    ; Optional framebuffer request: let GRUB select the actual video mode.
    dw 5, 1
    dd 20
    dd 0, 0, 0
    align 8, db 0
    dw 0, 0
    dd 8
header_end:

section .rodata align=16
boot_gdt:
    dq 0
    dq 0x00AF9A000000FFFF
    dq 0x00CF92000000FFFF
boot_gdt_end:
boot_gdtr:
    dw boot_gdt_end - boot_gdt - 1
    dd boot_gdt

section .bss align=4096
pml4: resq 512
pdpt: resq 512
pd_tables: resq 2048
align 16
global stack_bottom
stack_bottom: resb 32768
global stack_top
stack_top:
saved_magic: resd 1
saved_info: resd 1

section .text
global _start
extern kernel_entry64
_start:
    cli
    cld
    mov esp, stack_top
    mov [saved_magic], eax
    mov [saved_info], ebx
    cmp eax, 0x36D76289
    jne .fail

    ; Verify extended CPUID Long Mode support.
    mov eax, 0x80000000
    cpuid
    cmp eax, 0x80000001
    jb .fail
    mov eax, 0x80000001
    cpuid
    test edx, 1 << 29
    jz .fail

    ; Multiboot2 guarantees flat data segments, but explicitly use DS for ES.
    ; REP STOSD writes through ES while still in protected mode.
    mov ax, ds
    mov es, ax

    ; Clear all six bootstrap page-table pages.
    xor eax, eax
    mov edi, pml4
    mov ecx, 6144
    rep stosd

    ; Identity-map the first four GiB with supervisor 2 MiB pages.
    mov eax, pdpt
    or eax, 3
    mov [pml4], eax
    xor ecx, ecx
.setup_pdpt:
    mov eax, ecx
    shl eax, 12
    add eax, pd_tables
    or eax, 3
    mov [pdpt + ecx * 8], eax
    inc ecx
    cmp ecx, 4
    jb .setup_pdpt

    xor ecx, ecx
.setup_pd:
    mov eax, ecx
    shl eax, 21
    or eax, 0x83
    mov [pd_tables + ecx * 8], eax
    inc ecx
    cmp ecx, 2048
    jb .setup_pd

    lgdt [boot_gdtr]
    mov eax, cr4
    or eax, 1 << 5
    mov cr4, eax
    mov eax, pml4
    mov cr3, eax
    mov ecx, 0xC0000080
    rdmsr
    or eax, 1 << 8
    wrmsr
    mov eax, cr0
    or eax, 0x80000001
    mov cr0, eax
    jmp 0x08:long_mode_entry
.fail:
    cli
    hlt
    jmp .fail

BITS 64
long_mode_entry:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov ss, ax
    xor eax, eax
    mov fs, ax
    mov gs, ax
    lea rsp, [rel stack_top]
    and rsp, -16
    xor ebp, ebp
    mov edi, [rel saved_magic]
    mov esi, [rel saved_info]
    call kernel_entry64
.halt:
    cli
    hlt
    jmp .halt

section .note.GNU-stack noalloc noexec nowrite progbits
