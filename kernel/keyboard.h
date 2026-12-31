// kernel/keyboard.h
#ifndef KEYBOARD_H
#define KEYBOARD_H
#include <stdint.h>

class Keyboard {
public:
    enum : uint8_t { KeyUp=128, KeyDown, KeyLeft, KeyRight, KeyShiftTab, KeyPageUp, KeyPageDown, KeyShiftPageUp, KeyShiftPageDown };
    static void init();
    static void handler();
    static char get_char();
    static bool has_key();
private:
    static volatile uint8_t queue_head;
    static volatile uint8_t queue_tail;
    static volatile char key_queue[64];
    static const char scancode_to_ascii[128];
};
#endif
