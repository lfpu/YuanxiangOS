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
    dd 0x1BADB002              ; magic
    dd 0x00000007              ; flags: bit0=align, bit1=meminfo, bit2=video
    dd -(0x1BADB002 + 0x00000007) ; checksum
    ; a.out 相关（ELF 不需要，填 0）
    dd 0, 0, 0, 0, 0
    ; 显示模式请求
    dd 0                       ; mode_type: 0=线性图形
    dd 640                     ; width
    dd 480                     ; height
    dd 8                       ; depth (8 = 256色, 32 = 真彩)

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
stack_top:

; ============================================
; 保存 Multiboot 信息指针
; ============================================
section .data
global multiboot_info_ptr
multiboot_info_ptr: dd 0

; ============================================
; Entry
; ============================================
section .text
global _start

_start:
    mov esp, stack_top

    ; ★ 保存 Multiboot info 指针（EBX 中）
    mov [multiboot_info_ptr], ebx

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
    call isr_common_handler
    add esp, 4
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
    call irq_common_handler
    add esp, 4
    pop gs
    pop fs
    pop es
    pop ds
    popa
    add esp, 8
    iret