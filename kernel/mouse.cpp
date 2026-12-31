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
volatile int8_t Mouse::mouse_bytes[4] = {0, 0, 0, 0};

bool Mouse::wait_write() {
    for (unsigned i = 0; i < 100000u; ++i) {
        const uint8_t status = inb(0x64);
        if (status == 0xFFu) return false;
        if ((status & 0x02u) == 0) return true;
    }
    return false;
}

bool Mouse::wait_read() {
    for (unsigned i = 0; i < 100000u; ++i) {
        const uint8_t status = inb(0x64);
        if (status == 0xFFu) return false;
        if (status & 0x01u) return true;
    }
    return false;
}

namespace {
    volatile uint32_t completed_packets=0;
    volatile uint32_t overflow_count=0;
    uint32_t configured_rate=0;
    bool wheel_mode=false;
    volatile int wheel_delta=0;
}

uint32_t Mouse::packet_sequence(){return completed_packets;}
uint32_t Mouse::overflow_packets(){return overflow_count;}
uint32_t Mouse::sample_rate(){return configured_rate;}
bool Mouse::wheel_supported(){return wheel_mode;}
int Mouse::take_wheel_delta(){
    const int result=wheel_delta;
    wheel_delta=0;
    return result;
}

bool Mouse::send_command(uint8_t cmd) {
    if (!wait_write()) return false;
    outb(0x64, 0xD4);
    if (!wait_write()) return false;
    outb(0x60, cmd);
    for(unsigned i=0;i<100000u;++i){
        const uint8_t status=inb(0x64);
        if(status==0xFFu)return false;
        if((status&0x21u)==0x21u){
            const uint8_t reply=inb(0x60);
            return reply==0xFAu;
        }
    }
    return false;
}

void Mouse::handler() {
    uint8_t status = inb(0x64);
    if ((status & 0x21u)!=0x21u) return;

    int8_t data = (int8_t)inb(0x60);

    switch (mouse_cycle) {
        case 0:
            mouse_bytes[0] = data;
            if (!(data & 0x08)) return;
            mouse_cycle = 1;
            break;
        case 1:
            mouse_bytes[1] = data;
            mouse_cycle = 2;
            break;
        case 2:
            mouse_bytes[2] = data;
            if (wheel_mode) { mouse_cycle = 3; break; }
            mouse_cycle = 0;
            break;
        case 3:
            mouse_bytes[3] = data;
            mouse_cycle = 0;
            break;
        default:
            mouse_cycle = 0;
            return;
    }
    // Publish movement and buttons only after a complete packet.
    if (mouse_cycle != 0) return;
    if (wheel_mode) {
        int delta = -static_cast<int>(mouse_bytes[3]);
        int pending = wheel_delta + delta;
        wheel_delta = pending > 127 ? 127 : pending < -127 ? -127 : pending;
    }
    {

            left_btn  = (mouse_bytes[0] & 0x01) != 0;
            right_btn = (mouse_bytes[0] & 0x02) != 0;

    int dx = static_cast<uint8_t>(mouse_bytes[1]);
    int dy = static_cast<uint8_t>(mouse_bytes[2]);
    if (mouse_bytes[0] & 0x10) dx -= 256;
    if (mouse_bytes[0] & 0x20) dy -= 256;
    const uint8_t header=static_cast<uint8_t>(mouse_bytes[0]);
    if(header&0xC0u)++overflow_count;
    // Preserve direction and the unaffected axis when an overflow occurs.
    if(header&0x40u)dx=(header&0x10u)?-256:255;
    if(header&0x80u)dy=(header&0x20u)?-256:255;

            mouse_x += dx;
            mouse_y -= dy;

            // ★ 使用 VGA 动态分辨率做边界
            int max_w = VGA::width();
            int max_h = VGA::height();
            if (mouse_x < 0) mouse_x = 0;
            if (mouse_x >= max_w) mouse_x = max_w - 1;
            if (mouse_y < 0) mouse_y = 0;
            if (mouse_y >= max_h) mouse_y = max_h - 1;
            ++completed_packets;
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

    configured_rate = 0;
    wheel_mode = false;
    wheel_delta = 0;
    mouse_cycle = 0;
    left_btn = right_btn = false;
    register_irq_handler(12, nullptr);
    // An absent or unresponsive i8042 must not block desktop startup.
    if (!wait_write()) return;
    outb(0x64, 0xA8);

    if (!wait_write()) return;
    outb(0x64, 0x20);
    if (!wait_read()) return;
    const uint8_t status = inb(0x64);
    if (status == 0xFFu || (status & 0x21u) != 0x01u) return;
    uint8_t config = inb(0x60);
    config |= 0x02u;
    config &= ~0x20u;
    if (!wait_write()) return;
    outb(0x64, 0x60);
    if (!wait_write()) return;
    outb(0x60, config);

    if (!send_command(0xF5) || !send_command(0xF6)) return;
    // IntelliMouse negotiation: reporting remains disabled until packet format is known.
    const bool negotiated = send_command(0xF3) && send_command(200) &&
                            send_command(0xF3) && send_command(100) &&
                            send_command(0xF3) && send_command(80);
    bool known_id = false;
    if (negotiated && send_command(0xF2)) {
        for (unsigned i=0; i<100000u; ++i) {
            const uint8_t status=inb(0x64);
            if (status==0xFFu) break;
            if ((status&0x21u)==0x21u) {
                const uint8_t id=inb(0x60);
                wheel_mode=(id==3u);
                known_id=(id==0u || id==3u);
                break;
            }
        }
    }
    // Restore defaults on failed or unsupported negotiation.
    if (!known_id) {
        wheel_mode=false;
        if (!send_command(0xF6)) return;
    }
    uint32_t rate = known_id ? 80u : 100u;
    if (send_command(0xF3) && send_command(200)) rate = 200;
    if (!send_command(0xF4)) return;
    configured_rate = rate;
    mouse_cycle = 0;
    register_irq_handler(12, Mouse::handler);
}