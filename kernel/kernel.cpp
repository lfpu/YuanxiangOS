// kernel/kernel.cpp
#include "vga.h"
#include "idt.h"
#include "keyboard.h"
#include "mouse.h"
#include "gui.h"
#include "fs.h"
#include "memory/memory_init.h"
#include "process/user_probe_test.h"

extern "C" int main() {
    // 1. 中断
    IDT::init();

    // Initialize graphics before input to use the actual screen dimensions.
    VGA::init();
    if (!VGA::ready()) {
        // Do not write to an invalid or unsupported physical framebuffer.
        while (true) asm volatile("cli; hlt");
    }
    // COM1 is initialized by VGA::init. Initialize memory before IRQs.
    // Built-in applications remain usable if dynamic memory is unavailable.
    GraphOS::Memory::initialize();
    VGA::show_boot_logo();
    Keyboard::init();
    Mouse::init();
    FS::init();
    if (!GraphOS::Process::run_user_probe_test()) {
        while (true) asm volatile("cli; hlt");
    }
    IDT::enable_interrupts();
    // 7. GUI
    GUI::init();
    GUI::run();

    while (1) asm volatile("hlt");
    return 0;
}