// kernel/vga.h
#ifndef VGA_H
#define VGA_H

#include <stdint.h>

// Maximum supported physical framebuffer resolution.
#define VGA_MAX_WIDTH 1920
#define VGA_MAX_HEIGHT 1080
#define VGA_MAX_PIXELS (VGA_MAX_WIDTH * VGA_MAX_HEIGHT)
static_assert(VGA_MAX_PIXELS * sizeof(uint32_t) == 8294400u, "1920x1080 RGB composition buffer capacity");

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
    // Modern grayscale UI fonts; legacy 8x8 APIs remain available.
    static int ui_char_width(char c,bool mono=false);
    static int ui_text_width(const char* text,bool mono=false);
    static int ui_font_height(bool mono=false);
    static void draw_ui_char_rgb(int x,int y,char c,uint32_t rgb,bool mono=false,int max_width=16,int max_height=16);
    static void draw_ui_char(int x,int y,char c,uint8_t color,bool mono=false,int max_width=16,int max_height=16);
    static void draw_char_bg(int x, int y, char c, uint8_t fg, uint8_t bg);
    static void draw_string(int x, int y, const char* str, uint8_t color);
    static void draw_string_bg(int x, int y, const char* str, uint8_t fg, uint8_t bg);
    static void swap_buffers();
    static void present_rect(int x,int y,int w,int h);
    static uint32_t presented_pixels();
    static uint32_t presented_bytes();
    static uint32_t present_calls();
    static void reset_present_stats();
    // Optional screen-sized wallpaper cache, allocated outside the kernel heap.
    static bool cache_wallpaper();
    static bool restore_wallpaper();
    // Restrict composition to the current damage rectangle.
    static void set_clip(int x,int y,int w,int h);
    static void reset_clip();
    static void get_clip(int& x,int& y,int& w,int& h);
    // Capture and restore opaque RGB window content in compositor context.
    static bool capture_rgb(int x,int y,int w,int h,uint32_t* output);
    static void blit_rgb(int x,int y,int w,int h,const uint32_t* pixels,int stride);
    static void set_palette(uint8_t index, uint8_t r, uint8_t g, uint8_t b);
    static void init_palette();
    static void draw_cursor(int x, int y);
    static void hide_cursor();
    static void show_cursor(int x,int y);
    static void move_cursor(int x,int y);
    
    // macOS 风格增强绘图函数
    static void fill_rounded_rect(int x, int y, int w, int h, int radius, uint8_t color);
    static void draw_rounded_rect(int x, int y, int w, int h, int radius, uint8_t color);
    static void draw_shadow(int x, int y, int w, int h, int shadow_size, uint8_t shadow_color, bool opaque=false);
    static void fill_gradient_h(int x, int y, int w, int h, uint8_t color1, uint8_t color2);
    static void fill_gradient_v(int x, int y, int w, int h, uint8_t color1, uint8_t color2);

    // 运行时获取实际分辨率
    static int width();
    static int height();

    static bool ready();
    static bool true_color();
    static int bits_per_pixel();
    static uintptr_t framebuffer_address();
    static int framebuffer_pitch();
    static bool native_rgb32();
    static void set_rgb(int x,int y,uint32_t rgb);
    static uint32_t get_rgb(int x,int y);
    static void blend_pixel(int x,int y,uint32_t rgb,uint8_t alpha);
    static void fill_rgb(int x,int y,int w,int h,uint32_t rgb);
    static void blend_rounded_rect(int x,int y,int w,int h,int radius,uint32_t rgb,uint8_t alpha);
    static void show_boot_logo();
    static void draw_logo(int x,int y,int size,uint32_t rgb);
private:
    static uint32_t fb_addr;      // 帧缓冲地址
    static uint32_t fb_pitch;     // 每行字节数
    static int fb_width;
    static int fb_height;
    static uint8_t fb_bpp;

    // RGB888 software composition buffer; retained palette APIs remain compatible.
    static uint32_t back_buffer[VGA_MAX_PIXELS];
    static uint32_t palette_rgb[256];
    static uint8_t red_pos, red_bits, green_pos, green_bits, blue_pos, blue_bits;
    static bool direct_color;
    static bool framebuffer_ready;
};

#endif