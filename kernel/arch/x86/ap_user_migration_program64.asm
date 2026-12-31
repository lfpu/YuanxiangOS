BITS 64
section .rodata align=16

global ap_user_migration_program_start
global ap_user_migration_program_end
global ap_user_migration_resume
global ap_user_migration_terminal

; Position-independent trusted Ring3 acceptance payload.
; Preserve a persistent stack frame and register state across INT 0x80.
; RDI = total iterations, RBX = seed, RSI = multiplier, RDX = increment.
; No absolute references, external calls, device access or privileged code.
ap_user_migration_program_start:
    push rbp
    mov rbp, rsp
    push rbx
    push rdx
    xor rax, rax
    mov r8, rbx
    mov r9, rsi
    mov r10, rdx
    mov r11, rdi
    mov r12, rbx
    mov r13, rsi
    mov r14, rdx
    mov r15, rdi
.loop:
    imul rbx, rsi
    add rbx, rdx
    inc rax
    mov rcx, rax
    cmp rax, rdi
    int 0x80
ap_user_migration_resume:
    jne ap_user_migration_program_start.loop
    cmp r8, [rbp-8]
    jne ap_user_migration_bad
    cmp r10, [rbp-16]
    jne ap_user_migration_bad
    add rsp, 16
    pop rbp
    int 0x80
ap_user_migration_terminal:
    ud2
ap_user_migration_bad:
    ud2
ap_user_migration_program_end:

section .note.GNU-stack noalloc noexec nowrite progbits
