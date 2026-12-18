[bits 32]

extern isr_common_handler
extern irq_common_handler
extern main

; ============================================
; Multiboot Header（请求图形模式）
; ============================================
section .multiboot
align 4
mboot_header:
dd 0x1BADB002 ; Multiboot 1 magic
dd 0x00000007 ; module alignment, memory information, graphics request
dd -(0x1BADB002 + 0x00000007) ; checksum
; Reserved address fields for ELF loading.
dd 0, 0, 0, 0, 0
; Request linear graphics without imposing resolution or colour depth.
dd 0 ; mode_type: linear graphics
dd 0 ; width selected by bootloader
dd 0 ; height selected by bootloader
dd 0 ; depth selected by bootloader

; ============================================
; GDT
; ============================================
section .data
align 16
gdt_start:
    dd 0x00000000, 0x00000000
    dw 0xFFFF, 0x0000
    db 0x00, 10011010b, 11001111b, 0x00
    dw 0xFFFF, 0x0000
    db 0x00, 10010010b, 11001111b, 0x00
gdt_end:

gdt_descriptor:
    dw gdt_end - gdt_start - 1
    dd gdt_start

; ============================================
; 栈
; ============================================
section .bss
align 16
stack_bottom:
    resb 32768                 ; 32KB 栈（高分辨率需要更多）
global stack_top
stack_top:

; ============================================
; 保存 Multiboot 信息指针
; ============================================
section .data
global multiboot_info_ptr
global multiboot_boot_magic
multiboot_info_ptr: dd 0
multiboot_boot_magic: dd 0

; ============================================
; Entry
; ============================================
section .text
global _start

_start:
    mov esp, stack_top

    ; ★ 保存 Multiboot info 指针（EBX 中）
    mov [multiboot_info_ptr], ebx
mov [multiboot_boot_magic], eax

    lgdt [gdt_descriptor]
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    jmp 0x08:.flush_cs

.flush_cs:
    cli
    call main

.hang:
    cli
    hlt
    jmp .hang

; ============================================
; ISR
; ============================================
%macro ISR_NO_ERR 1
global isr%1
isr%1:
    cli
    push 0
    push %1
    jmp isr_common
%endmacro

%macro ISR_ERR 1
global isr%1
isr%1:
    cli
    push %1
    jmp isr_common
%endmacro

ISR_NO_ERR 0
ISR_NO_ERR 1
ISR_NO_ERR 2
ISR_NO_ERR 3
ISR_NO_ERR 4
ISR_NO_ERR 5
ISR_NO_ERR 6
ISR_NO_ERR 7
ISR_ERR    8
ISR_NO_ERR 9
ISR_ERR    10
ISR_ERR    11
ISR_ERR    12
ISR_ERR    13
ISR_ERR    14
ISR_NO_ERR 15
ISR_NO_ERR 16
ISR_ERR 17
ISR_NO_ERR 18
ISR_NO_ERR 19
ISR_NO_ERR 20
ISR_ERR 21
ISR_NO_ERR 22
ISR_NO_ERR 23
ISR_NO_ERR 24
ISR_NO_ERR 25
ISR_NO_ERR 26
ISR_NO_ERR 27
ISR_NO_ERR 28
ISR_ERR 29
ISR_ERR 30
ISR_NO_ERR 31

isr_common:
    pusha
    push ds
    push es
    push fs
    push gs
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov eax, esp
    push eax
    cld
    call isr_common_handler
    add esp, 4
    test eax, eax
    jnz process_return_kernel
    pop gs
    pop fs
    pop es
    pop ds
    popa
    add esp, 8
    iret

; ============================================
; IRQ
; ============================================
%macro IRQ 1
global irq%1
irq%1:
    cli
    push 0
    push %1
    jmp irq_common
%endmacro

IRQ 0
IRQ 1
IRQ 2
IRQ 3
IRQ 4
IRQ 5
IRQ 6
IRQ 7
IRQ 8
IRQ 9
IRQ 10
IRQ 11
IRQ 12
IRQ 13
IRQ 14
IRQ 15

irq_common:
    pusha
    push ds
    push es
    push fs
    push gs
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov eax, esp
    push eax
    cld
    call irq_common_handler
    add esp, 4
    test eax, eax
    jnz process_return_kernel
    pop gs
    pop fs
    pop es
    pop ds
    popa
    add esp, 8
    iret

; ============================================
; V3 user-mode execution boundary
; ============================================
section .bss
align 4
process_kernel_esp: resd 1

section .text
global process_enter_user
global process_return_kernel

; void process_enter_user(const UserContext* context)
; Called with interrupts disabled and process CR3 already loaded.
process_enter_user:
    push ebp
    push ebx
    push esi
    push edi
    mov [process_kernel_esp], esp
    mov eax, [esp + 20]

    ; Construct privilege-changing IRET frame.
    push dword 0x23
    push dword [eax + 32]
    mov edx, [eax + 36]
    and edx, 0x00000CD5
    or edx, 0x202
    push edx
    push dword 0x1B
    push dword [eax + 28]

    mov dx, 0x23
    mov ds, dx
    mov es, dx
    mov fs, dx
    mov gs, dx

    mov edi, [eax + 0]
    mov esi, [eax + 4]
    mov ebp, [eax + 8]
    mov ebx, [eax + 12]
    mov edx, [eax + 16]
    mov ecx, [eax + 20]
    mov eax, [eax + 24]
    iret

; Abandon the user interrupt frame and restore the kernel continuation.
; Interrupts remain disabled until the dispatcher restores its flags.
process_return_kernel:
    cli
    cld
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov esp, [process_kernel_esp]
    pop edi
    pop esi
    pop ebx
    pop ebp
    ret

; Development control gate: yield / exit.
ISR_NO_ERR 128
