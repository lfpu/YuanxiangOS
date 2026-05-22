// kernel/mouse.cpp
#include "mouse.h"
#include "idt.h"
#include "port.h"
#include "vga.h"

volatile int Mouse::mouse_x = 320;
volatile int Mouse::mouse_y = 240;
volatile bool Mouse::left_btn = false;
volatile bool Mouse::right_btn = false;
volatile uint8_t Mouse::mouse_cycle = 0;
volatile int8_t Mouse::mouse_bytes[3] = {0, 0, 0};

void Mouse::wait_write() {
    int timeout = 100000;
    while (timeout--) {
        if ((inb(0x64) & 0x02) == 0) return;
    }
}

void Mouse::wait_read() {
    int timeout = 100000;
    while (timeout--) {
        if (inb(0x64) & 0x01) return;
    }
}

void Mouse::send_command(uint8_t cmd) {
    wait_write();
    outb(0x64, 0xD4);
    wait_write();
    outb(0x60, cmd);
    wait_read();
    inb(0x60);
}

void Mouse::handler() {
    uint8_t status = inb(0x64);
    if (!(status & 0x20)) return;

    int8_t data = (int8_t)inb(0x60);

    switch (mouse_cycle) {
        case 0:
            mouse_bytes[0] = data;
            if (data & 0x08) mouse_cycle = 1;
            break;
        case 1:
            mouse_bytes[1] = data;
            mouse_cycle = 2;
            break;
        case 2:
            mouse_bytes[2] = data;
            mouse_cycle = 0;

            left_btn  = (mouse_bytes[0] & 0x01) != 0;
            right_btn = (mouse_bytes[0] & 0x02) != 0;

            int dx = mouse_bytes[1];
            int dy = mouse_bytes[2];
            if (mouse_bytes[0] & 0x10) dx |= 0xFFFFFF00;
            if (mouse_bytes[0] & 0x20) dy |= 0xFFFFFF00;

            mouse_x += dx;
            mouse_y -= dy;

            // ★ 使用 VGA 动态分辨率做边界
            int max_w = VGA::width();
            int max_h = VGA::height();
            if (mouse_x < 0) mouse_x = 0;
            if (mouse_x >= max_w) mouse_x = max_w - 1;
            if (mouse_y < 0) mouse_y = 0;
            if (mouse_y >= max_h) mouse_y = max_h - 1;
            break;
    }
}

int Mouse::get_x() { return mouse_x; }
int Mouse::get_y() { return mouse_y; }
bool Mouse::left_button() { return left_btn; }
bool Mouse::right_button() { return right_btn; }

void Mouse::init() {
    // 初始位置居中
    mouse_x = VGA::width() / 2;
    mouse_y = VGA::height() / 2;

    wait_write();
    outb(0x64, 0xA8);

    wait_write();
    outb(0x64, 0x20);
    wait_read();
    uint8_t config = inb(0x60);
    config |= 0x02;
    config &= ~0x20;
    wait_write();
    outb(0x64, 0x60);
    wait_write();
    outb(0x60, config);

    send_command(0xF6);
    send_command(0xF4);

    register_irq_handler(12, Mouse::handler);
}