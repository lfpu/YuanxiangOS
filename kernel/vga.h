// kernel/vga.h
#ifndef VGA_H
#define VGA_H

#include <stdint.h>

// 支持最大分辨率 1024x768，运行时从 Multiboot 获取实际值
#define VGA_MAX_WIDTH   1024
#define VGA_MAX_HEIGHT  768
#define VGA_MAX_PIXELS  (VGA_MAX_WIDTH * VGA_MAX_HEIGHT)

namespace Color {
    enum : uint8_t {
        BLACK = 0, BLUE = 1, GREEN = 2, CYAN = 3,
        RED = 4, MAGENTA = 5, BROWN = 6, LIGHT_GRAY = 7,
        DARK_GRAY = 8, LIGHT_BLUE = 9, LIGHT_GREEN = 10, LIGHT_CYAN = 11,
        LIGHT_RED = 12, PINK = 13, YELLOW = 14, WHITE = 15,
        DARK_BLUE = 16, SKY_BLUE = 17, ORANGE = 18,
        TITLE_BLUE = 19, TITLE_BLUE2 = 20, DESKTOP_TEAL = 21,
        TASKBAR_DARK = 22, TASKBAR_MID = 23,
        BTN_FACE = 24, BTN_LIGHT = 25, BTN_SHADOW = 26,
        WIN_BG = 27, MENU_HI = 28,
        DESKTOP_BG1 = 29, DESKTOP_BG2 = 30,
        SCROLLBAR = 31, SHADOW = 32,
        CLOSE_RED = 33, CLOSE_RED_HI = 34, MIN_GRAY = 35,
        TEXT_GRAY = 36, BORDER_DARK = 37,
        GRADIENT1 = 38, GRADIENT2 = 39, GRADIENT3 = 40, GRADIENT4 = 41,
        ACCENT = 42, ICON_BLUE = 43, ICON_GREEN = 44, ICON_YELLOW = 45,
        // macOS 风格颜色
        MACOS_BG_LIGHT = 46, MACOS_GRAY = 47, MACOS_BLUE = 48,
        MACOS_RED = 49, MACOS_GREEN = 50, MACOS_YELLOW = 51,
        MACOS_PURPLE = 52, MACOS_CYAN = 53, MACOS_ORANGE = 54, MACOS_PINK = 55,
    };
}

class VGA {
public:
    static void init();
    static void set_pixel(int x, int y, uint8_t color);
    static uint8_t get_pixel(int x, int y);
    static void clear(uint8_t color);
    static void fill_rect(int x, int y, int w, int h, uint8_t color);
    static void draw_rect(int x, int y, int w, int h, uint8_t color);
    static void draw_hline(int x, int y, int w, uint8_t color);
    static void draw_vline(int x, int y, int h, uint8_t color);
    static void draw_line(int x0, int y0, int x1, int y1, uint8_t color);
    static void draw_circle(int cx, int cy, int r, uint8_t color);
    static void fill_circle(int cx, int cy, int r, uint8_t color);
    static void draw_char(int x, int y, char c, uint8_t color);
    static void draw_char_bg(int x, int y, char c, uint8_t fg, uint8_t bg);
    static void draw_string(int x, int y, const char* str, uint8_t color);
    static void draw_string_bg(int x, int y, const char* str, uint8_t fg, uint8_t bg);
    static void swap_buffers();
    static void set_palette(uint8_t index, uint8_t r, uint8_t g, uint8_t b);
    static void init_palette();
    static void draw_cursor(int x, int y);
    
    // macOS 风格增强绘图函数
    static void fill_rounded_rect(int x, int y, int w, int h, int radius, uint8_t color);
    static void draw_rounded_rect(int x, int y, int w, int h, int radius, uint8_t color);
    static void draw_shadow(int x, int y, int w, int h, int shadow_size, uint8_t shadow_color);
    static void fill_gradient_h(int x, int y, int w, int h, uint8_t color1, uint8_t color2);
    static void fill_gradient_v(int x, int y, int w, int h, uint8_t color1, uint8_t color2);

    // 运行时获取实际分辨率
    static int width();
    static int height();

private:
    static uint32_t fb_addr;      // 帧缓冲地址
    static uint32_t fb_pitch;     // 每行字节数
    static int fb_width;
    static int fb_height;
    static uint8_t fb_bpp;

    // 后备缓冲区（支持最大 1024x768）
    static uint8_t back_buffer[VGA_MAX_PIXELS];
};

#endif