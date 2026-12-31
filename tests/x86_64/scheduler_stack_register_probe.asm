; Verify the complete SysV callee-saved register contract.
BITS 64
DEFAULT REL
section .text
extern scheduler_stack_call64

global scheduler_stack_register_probe
scheduler_stack_register_probe:
    push rbp
    push rbx
    push r12
    push r13
    push r14
    push r15
    sub rsp, 8
    mov rbp, 0x1122334455667788
    mov rbx, 0x2233445566778899
    mov r12, 0x33445566778899AA
    mov r13, 0x445566778899AABB
    mov r14, 0x5566778899AABBCC
    mov r15, 0x66778899AABBCCDD
    call scheduler_stack_call64
    mov rax, 0x1122334455667788
    cmp rbp, rax
    jne .failed
    mov rax, 0x2233445566778899
    cmp rbx, rax
    jne .failed
    mov rax, 0x33445566778899AA
    cmp r12, rax
    jne .failed
    mov rax, 0x445566778899AABB
    cmp r13, rax
    jne .failed
    mov rax, 0x5566778899AABBCC
    cmp r14, rax
    jne .failed
    mov rax, 0x66778899AABBCCDD
    cmp r15, rax
    jne .failed
    mov eax, 1
    jmp .restore
.failed:
    xor eax, eax
.restore:
    add rsp, 8
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    pop rbp
    ret

section .note.GNU-stack noalloc noexec nowrite progbits
