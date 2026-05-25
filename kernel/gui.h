// kernel/gui.h
#ifndef GUI_H
#define GUI_H

#include <stdint.h>

class GUI {
public:
    static void init();
    static void update();
    static void run();

private:
    static void draw_desktop();
    static void draw_taskbar();
    static void draw_start_menu();
    static void draw_window(int x, int y, int w, int h, const char* title, bool active);
    static void draw_button_3d(int x, int y, int w, int h, const char* label, bool pressed);
    static void draw_textbox(int x, int y, int w, int h, const char* text, bool focused);
    static void draw_desktop_icons();
    static void draw_icon(int x, int y, uint8_t type, const char* label);
    static void draw_clock();
    static bool point_in_rect(int px, int py, int rx, int ry, int rw, int rh);

    static void draw_files_app(int x, int y, int w, int h);
    static void draw_wrapped_text(int x, int y, int w, const char* text, uint8_t color);
};

#endif