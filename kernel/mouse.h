// kernel/mouse.h
#ifndef MOUSE_H
#define MOUSE_H

#include <stdint.h>

class Mouse {
public:
    static void init();
    static void handler();
    static int get_x();
    static int get_y();
    static bool left_button();
    static bool right_button();
    static uint32_t packet_sequence();
    static uint32_t overflow_packets();
    static uint32_t sample_rate();
    // Consume while local interrupts are disabled.
    static int take_wheel_delta();
    static bool wheel_supported();

private:
    static bool wait_write();
    static bool wait_read();
    static bool send_command(uint8_t cmd);
    
    static volatile int mouse_x;
    static volatile int mouse_y;
    static volatile bool left_btn;
    static volatile bool right_btn;
    static volatile uint8_t mouse_cycle;
    static volatile int8_t mouse_bytes[4];
};

#endif