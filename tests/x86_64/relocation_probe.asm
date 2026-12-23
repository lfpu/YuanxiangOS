BITS 64
DEFAULT REL
GLOBAL relocation_probe_entry

SECTION .text
relocation_probe_entry:
    mov rax, [rel relocated_pointer]
    lea rdx, [rel expected_value]
    cmp rax, rdx
    jne .fail
    mov rax, [rax]
    mov rdx, 0x123456789ABCDEF0
    cmp rax, rdx
    jne .fail
    xor eax, eax
    ret
.fail:
    mov eax, 1
    ret

SECTION .data ALIGN=8
expected_value: dq 0x123456789ABCDEF0
relocated_pointer: dq expected_value

SECTION .note.GNU-stack noalloc noexec nowrite progbits

SECTION .rodata ALIGN=8
    dq 0x52454C4136345445
