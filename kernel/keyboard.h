// kernel/keyboard.h
#ifndef KEYBOARD_H
#define KEYBOARD_H

#include <stdint.h>

class Keyboard {
public:
    static void init();
    static void handler();
    static char get_char();
    static bool has_key();

private:
    static volatile char last_key;
    static volatile bool key_ready;
    static const char scancode_to_ascii[128];
};

#endif