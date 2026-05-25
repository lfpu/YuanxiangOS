// kernel/kernel.cpp
#include "vga.h"
#include "idt.h"
#include "keyboard.h"
#include "mouse.h"
#include "gui.h"
#include "fs.h"

extern "C" int main() {
    // 1. 中断
    IDT::init();

    // 2. 设备
    Keyboard::init();
    Mouse::init();

    // 3. 开中断
    IDT::enable_interrupts();

    // 4. 图形（从 Multiboot 获取 VESA 帧缓冲）
    VGA::init();

    // 5. 文件系统
    FS::init();

    // 6. 鼠标居中（VGA init 后才知道分辨率）
    // Mouse::init 中已处理

    // 7. GUI
    GUI::init();
    GUI::run();

    while (1) asm volatile("hlt");
    return 0;
}