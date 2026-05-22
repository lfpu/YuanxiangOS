// kernel/keyboard.cpp
#include "keyboard.h"
#include "idt.h"
#include "port.h"

volatile char Keyboard::last_key = 0;
volatile bool Keyboard::key_ready = false;

// 美式键盘扫描码表（简化版）
const char Keyboard::scancode_to_ascii[128] = {
    0,  27, '1','2','3','4','5','6','7','8','9','0','-','=','\b',
    '\t','q','w','e','r','t','y','u','i','o','p','[',']','\n',
    0,  'a','s','d','f','g','h','j','k','l',';','\'','`',
    0,  '\\','z','x','c','v','b','n','m',',','.','/',0,
    '*',0,  ' ', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0
};

void Keyboard::handler() {
    uint8_t scancode = inb(0x60);

    // 只处理按下事件（最高位为0）
    if (scancode < 128) {
        char c = scancode_to_ascii[scancode];
        if (c != 0) {
            last_key = c;
            key_ready = true;
        }
    }
}

char Keyboard::get_char() {
    key_ready = false;
    return last_key;
}

bool Keyboard::has_key() {
    return key_ready;
}

void Keyboard::init() {
    register_irq_handler(1, Keyboard::handler);
    
    // 清空键盘缓冲区
    while (inb(0x64) & 0x01) {
        inb(0x60);
    }
}