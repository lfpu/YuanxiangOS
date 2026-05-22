; boot/boot.asm
; 简单的引导加载程序 - 从磁盘加载内核并跳转到保护模式

[bits 16]
[org 0x7c00]

KERNEL_OFFSET equ 0x1000

; BIOS 将引导扇区加载到 0x7c00
boot_start:
    ; 设置段寄存器
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7c00
    mov bp, sp

    ; 保存启动驱动器号
    mov [BOOT_DRIVE], dl

    ; 打印启动消息
    mov si, MSG_BOOT
    call print_string_16

    ; 从磁盘加载内核
    call load_kernel

    ; 切换到保护模式
    call switch_to_pm

    jmp $

; ============================================
; 16位实模式下的函数
; ============================================

print_string_16:
    pusha
.loop:
    lodsb
    cmp al, 0
    je .done
    mov ah, 0x0e
    int 0x10
    jmp .loop
.done:
    popa
    ret

load_kernel:
    mov si, MSG_LOAD
    call print_string_16

    ; 使用 BIOS 中断读取磁盘 (改进版本)
    mov ax, KERNEL_OFFSET
    mov es, ax              ; 设置 ES 段
    xor bx, bx              ; BX = 0（段内偏移）
    
    mov ah, 0x02            ; BIOS 读磁盘功能
    mov al, 30              ; 读取 30 个扇区
    mov ch, 0               ; 柱面 0
    mov cl, 2               ; 从第2个扇区开始
    mov dh, 0               ; 磁头 0
    mov dl, [BOOT_DRIVE]    ; 驱动器号

    ; 重试机制
    mov cx, 3               ; 最多重试 3 次
.retry_loop:
    int 0x13
    jnc .load_ok            ; 成功则跳出
    
    loop .retry_loop        ; 重试
    jmp disk_error          ; 3 次都失败则报错

.load_ok:
    ret

disk_error:
    mov si, MSG_DISK_ERR
    call print_string_16
    jmp $

; ============================================
; GDT (全局描述符表)
; ============================================

gdt_start:

gdt_null:
    dd 0x0
    dd 0x0

gdt_code:
    dw 0xffff       ; Limit
    dw 0x0           ; Base (low)
    db 0x0           ; Base (middle)
    db 10011010b     ; Access byte
    db 11001111b     ; Flags + Limit (high)
    db 0x0           ; Base (high)

gdt_data:
    dw 0xffff
    dw 0x0
    db 0x0
    db 10010010b
    db 11001111b
    db 0x0

gdt_end:

gdt_descriptor:
    dw gdt_end - gdt_start - 1
    dd gdt_start

CODE_SEG equ gdt_code - gdt_start
DATA_SEG equ gdt_data - gdt_start

; ============================================
; 切换到32位保护模式
; ============================================

switch_to_pm:
    cli                     ; 关闭中断
    lgdt [gdt_descriptor]   ; 加载 GDT

    ; 设置 CR0 的 PE 位
    mov eax, cr0
    or eax, 0x1
    mov cr0, eax

    ; 远跳转到32位代码段
    jmp CODE_SEG:init_pm

[bits 32]

init_pm:
    ; 设置段寄存器
    mov ax, DATA_SEG
    mov ds, ax
    mov ss, ax
    mov es, ax
    mov fs, ax
    mov gs, ax

    mov ebp, 0x90000
    mov esp, ebp

    ; 跳转到内核
    call KERNEL_OFFSET

    jmp $

; ============================================
; 数据
; ============================================

BOOT_DRIVE:    db 0
MSG_BOOT:      db "Booting MiniOS...", 13, 10, 0
MSG_LOAD:      db "Loading kernel...", 13, 10, 0
MSG_DISK_ERR:  db "Disk read error!", 0

; 填充到510字节并添加引导签名
times 510 - ($ - $$) db 0
dw 0xaa55