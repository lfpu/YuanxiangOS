; Isolated AP bootstrap prototype. Assemble as a flat binary only.
; No integration with IPI delivery until the exception and resource paths
; have been implemented and verified. Fixed fixture address: 0x70000.
BITS 16
ORG 0

%ifndef BASE
%define BASE 0x70000
%endif

%if BASE < 0x70000 || BASE >= 0x77000 || (BASE & 0xFFF)
    %error Invalid isolated AP startup slot address
%endif
%define CONTEXT         0xE00
%define CTX_MAGIC       0
%define CTX_VERSION     4
%define CTX_CR3         8
%define CTX_LOGICAL_ID  12
%define CTX_APIC_ID     16
%define CTX_NX          20
%define CTX_STACK       24
%define CTX_ENTRY       32
%define CTX_RESOURCE    40
%define CTX_STAGE       48
%define CTX_OBSERVED    52
%define MAGIC           0x47524150
%define STAGE_ARMED     1
%define STAGE_LONG      2
%define STAGE_FAILED    0xFFFFFFFF
%define CODE32          0x08
%define DATA32          0x10
%define CODE64          0x18

start:
    cli
    cld
    mov ax, cs
    cmp ax, BASE >> 4
    jne stop16
    mov ds, ax
    mov es, ax
    ; Establish a private temporary real-mode stack inside the dedicated
    ; startup page. The reserved tail lies above the 64-byte context.
    mov ss, ax
    mov sp, 0x1000
    ; No BSP stack or shared runtime access.
    cmp dword [CONTEXT + CTX_MAGIC], MAGIC
    jne stop16
    cmp dword [CONTEXT + CTX_VERSION], 1
    jne stop16
    cmp dword [CONTEXT + CTX_STAGE], STAGE_ARMED
    jne stop16
    o32 lgdt [cs:gdt_pointer - $$]
    ; Keep the real-mode IDTR until entering protected mode.
    ; A small transition window remains; this is a controlled VM fixture.
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    jmp dword CODE32:(BASE + protected_mode - $$)

stop16:
    cli
    hlt
    jmp stop16

BITS 32
protected_mode:
    mov ax, DATA32
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov esp, BASE + 0x1000
    lidt [BASE + idt32_pointer - $$]
    xor eax, eax
    mov fs, ax
    mov gs, ax

    ; Confirm the physical xAPIC identity before touching any private stack.
    mov eax, 1
    cpuid
    shr ebx, 24
    mov [BASE + CONTEXT + CTX_OBSERVED], ebx
    cmp ebx, [BASE + CONTEXT + CTX_APIC_ID]
    jne fail32
    test edx, 1 << 5
    jz fail32
    test edx, 1 << 6
    jz fail32
    mov eax, 0x80000000
    cpuid
    cmp eax, 0x80000001
    jb fail32
    mov eax, 0x80000001
    cpuid
    test edx, 1 << 29
    jz fail32
    cmp dword [BASE + CONTEXT + CTX_NX], 0
    je .features_ok
    test edx, 1 << 20
    jz fail32
.features_ok:
    mov eax, [BASE + CONTEXT + CTX_CR3]
    test eax, 0xFFF
    jnz fail32
    cmp eax, 0x100000
    jb fail32
    mov eax, cr4
    or eax, 1 << 5
    mov cr4, eax
    mov eax, [BASE + CONTEXT + CTX_CR3]
    mov cr3, eax
    mov ecx, 0xC0000080
    rdmsr
    or eax, 1 << 8
    cmp dword [BASE + CONTEXT + CTX_NX], 0
    je .efer_ready
    or eax, 1 << 11
.efer_ready:
    wrmsr
    mov eax, cr0
    or eax, 0x80010001
    mov cr0, eax
    jmp CODE64:(BASE + long_mode - $$)

fail32:
    mov dword [BASE + CONTEXT + CTX_STAGE], STAGE_FAILED
    cli
.halt:
    hlt
    jmp .halt

BITS 64
long_mode:
    mov ax, DATA32
    mov ds, ax
    mov es, ax
    mov ss, ax
    xor eax, eax
    mov fs, ax
    mov gs, ax
    mov rbx, BASE + CONTEXT
    mov rsp, [rbx + CTX_STACK]
    lidt [rel idt64_pointer]
    xor ebp, ebp
    mov rdi, rbx
    mov rax, [rbx + CTX_ENTRY]
    mov dword [rbx + CTX_STAGE], STAGE_LONG
    ; SysV AMD64: stack top is 16-byte aligned before CALL.
    ; The eventual entry must load a private GDT/TSS and exception IDT,
    ; must never return and must not use the shared runtime or scheduler.
    call rax
    mov dword [rbx + CTX_STAGE], STAGE_FAILED
stop64:
    cli
    hlt
    jmp stop64

align 8, db 0
gdt:
    dq 0x0000000000000000
    dq 0x00CF9A000000FFFF
    dq 0x00CF92000000FFFF
    dq 0x00AF9A000000FFFF
gdt_end:
gdt_pointer:
    dw gdt_end - gdt - 1
    dd BASE + gdt - $$

; Temporary exception tables are used only during startup. All vectors
; terminate this AP without invoking the BSP exception subsystem.
; The protected-mode handler uses a flat physical address and CODE32.
BITS 32
transition_fault32:
    cli
    mov dword [BASE + CONTEXT + CTX_STAGE], STAGE_FAILED
.halt:
    hlt
    jmp .halt

BITS 64
transition_fault64:
    cli
    mov rax, BASE + CONTEXT
    mov dword [rax + CTX_STAGE], STAGE_FAILED
.halt:
    hlt
    jmp .halt

align 8, db 0
idt32:
%rep 32
    dw (BASE + transition_fault32 - $$) & 0xFFFF
    dw CODE32
    db 0
    db 0x8E
    dw (BASE + transition_fault32 - $$) >> 16
%endrep
idt32_end:
idt32_pointer:
    dw idt32_end - idt32 - 1
    dd BASE + idt32 - $$

align 16, db 0
idt64:
%rep 32
    dw (BASE + transition_fault64 - $$) & 0xFFFF
    dw CODE64
    db 0
    db 0x8E
    dw ((BASE + transition_fault64 - $$) >> 16) & 0xFFFF
    dd 0
    dd 0
%endrep
idt64_end:
idt64_pointer:
    dw idt64_end - idt64 - 1
    dq BASE + idt64 - $$

; The assembler must fail if code or descriptors overlap the context.
times CONTEXT - ($ - $$) db 0
