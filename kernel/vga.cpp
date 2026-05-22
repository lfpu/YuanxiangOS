// kernel/vga.cpp
#include "vga.h"
#include "port.h"
#include "multiboot.h"
// 静态成员
uint32_t VGA::fb_addr = 0xA0000;
uint32_t VGA::fb_pitch = 640;
int VGA::fb_width = 640;
int VGA::fb_height = 480;
uint8_t VGA::fb_bpp = 8;
uint8_t VGA::back_buffer[VGA_MAX_PIXELS];

int VGA::width() { return fb_width; }
int VGA::height() { return fb_height; }

// 8x8 字体
static const uint8_t font8x8[128][8] = {
    // 0-31: 控制字符
    {0,0,0,0,0,0,0,0}, {0,0,0,0,0,0,0,0}, {0,0,0,0,0,0,0,0}, {0,0,0,0,0,0,0,0},
    {0,0,0,0,0,0,0,0}, {0,0,0,0,0,0,0,0}, {0,0,0,0,0,0,0,0}, {0,0,0,0,0,0,0,0},
    {0,0,0,0,0,0,0,0}, {0,0,0,0,0,0,0,0}, {0,0,0,0,0,0,0,0}, {0,0,0,0,0,0,0,0},
    {0,0,0,0,0,0,0,0}, {0,0,0,0,0,0,0,0}, {0,0,0,0,0,0,0,0}, {0,0,0,0,0,0,0,0},
    {0,0,0,0,0,0,0,0}, {0,0,0,0,0,0,0,0}, {0,0,0,0,0,0,0,0}, {0,0,0,0,0,0,0,0},
    {0,0,0,0,0,0,0,0}, {0,0,0,0,0,0,0,0}, {0,0,0,0,0,0,0,0}, {0,0,0,0,0,0,0,0},
    {0,0,0,0,0,0,0,0}, {0,0,0,0,0,0,0,0}, {0,0,0,0,0,0,0,0}, {0,0,0,0,0,0,0,0},
    {0,0,0,0,0,0,0,0}, {0,0,0,0,0,0,0,0}, {0,0,0,0,0,0,0,0}, {0,0,0,0,0,0,0,0},
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}, // 32 space
    {0x18,0x18,0x18,0x18,0x18,0x00,0x18,0x00}, // 33 !
    {0x6C,0x6C,0x24,0x00,0x00,0x00,0x00,0x00}, // 34 "
    {0x24,0x7E,0x24,0x7E,0x24,0x00,0x00,0x00}, // 35 #
    {0x18,0x3E,0x58,0x3C,0x1A,0x7C,0x18,0x00}, // 36 $
    {0x00,0x62,0x64,0x08,0x10,0x26,0x46,0x00}, // 37 %
    {0x30,0x48,0x30,0x56,0x88,0x88,0x76,0x00}, // 38 &
    {0x18,0x18,0x30,0x00,0x00,0x00,0x00,0x00}, // 39 '
    {0x0C,0x18,0x30,0x30,0x30,0x18,0x0C,0x00}, // 40 (
    {0x30,0x18,0x0C,0x0C,0x0C,0x18,0x30,0x00}, // 41 )
    {0x00,0x24,0x18,0x7E,0x18,0x24,0x00,0x00}, // 42 *
    {0x00,0x18,0x18,0x7E,0x18,0x18,0x00,0x00}, // 43 +
    {0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x30}, // 44 ,
    {0x00,0x00,0x00,0x7E,0x00,0x00,0x00,0x00}, // 45 -
    {0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x00}, // 46 .
    {0x02,0x04,0x08,0x10,0x20,0x40,0x80,0x00}, // 47 /
    {0x3C,0x46,0x4A,0x52,0x62,0x62,0x3C,0x00}, // 48 0
    {0x18,0x38,0x18,0x18,0x18,0x18,0x7E,0x00}, // 49 1
    {0x3C,0x66,0x06,0x0C,0x18,0x30,0x7E,0x00}, // 50 2
    {0x3C,0x66,0x06,0x1C,0x06,0x66,0x3C,0x00}, // 51 3
    {0x0C,0x1C,0x2C,0x4C,0x7E,0x0C,0x0C,0x00}, // 52 4
    {0x7E,0x60,0x7C,0x06,0x06,0x66,0x3C,0x00}, // 53 5
    {0x1C,0x30,0x60,0x7C,0x66,0x66,0x3C,0x00}, // 54 6
    {0x7E,0x06,0x0C,0x18,0x30,0x30,0x30,0x00}, // 55 7
    {0x3C,0x66,0x66,0x3C,0x66,0x66,0x3C,0x00}, // 56 8
    {0x3C,0x66,0x66,0x3E,0x06,0x0C,0x38,0x00}, // 57 9
    {0x00,0x18,0x18,0x00,0x18,0x18,0x00,0x00}, // 58 :
    {0x00,0x18,0x18,0x00,0x18,0x18,0x30,0x00}, // 59 ;
    {0x0C,0x18,0x30,0x60,0x30,0x18,0x0C,0x00}, // 60 <
    {0x00,0x00,0x7E,0x00,0x7E,0x00,0x00,0x00}, // 61 =
    {0x30,0x18,0x0C,0x06,0x0C,0x18,0x30,0x00}, // 62 >
    {0x3C,0x66,0x06,0x0C,0x18,0x00,0x18,0x00}, // 63 ?
    {0x3C,0x66,0x6E,0x6A,0x6E,0x60,0x3C,0x00}, // 64 @
    {0x18,0x3C,0x66,0x66,0x7E,0x66,0x66,0x00}, // A
    {0x7C,0x66,0x66,0x7C,0x66,0x66,0x7C,0x00}, // B
    {0x3C,0x66,0x60,0x60,0x60,0x66,0x3C,0x00}, // C
    {0x78,0x6C,0x66,0x66,0x66,0x6C,0x78,0x00}, // D
    {0x7E,0x60,0x60,0x7C,0x60,0x60,0x7E,0x00}, // E
    {0x7E,0x60,0x60,0x7C,0x60,0x60,0x60,0x00}, // F
    {0x3C,0x66,0x60,0x6E,0x66,0x66,0x3E,0x00}, // G
    {0x66,0x66,0x66,0x7E,0x66,0x66,0x66,0x00}, // H
    {0x3C,0x18,0x18,0x18,0x18,0x18,0x3C,0x00}, // I
    {0x06,0x06,0x06,0x06,0x06,0x66,0x3C,0x00}, // J
    {0x66,0x6C,0x78,0x70,0x78,0x6C,0x66,0x00}, // K
    {0x60,0x60,0x60,0x60,0x60,0x60,0x7E,0x00}, // L
    {0x63,0x77,0x7F,0x6B,0x63,0x63,0x63,0x00}, // M
    {0x66,0x76,0x7E,0x7E,0x6E,0x66,0x66,0x00}, // N
    {0x3C,0x66,0x66,0x66,0x66,0x66,0x3C,0x00}, // O
    {0x7C,0x66,0x66,0x7C,0x60,0x60,0x60,0x00}, // P
    {0x3C,0x66,0x66,0x66,0x6A,0x6C,0x36,0x00}, // Q
    {0x7C,0x66,0x66,0x7C,0x6C,0x66,0x66,0x00}, // R
    {0x3C,0x66,0x60,0x3C,0x06,0x66,0x3C,0x00}, // S
    {0x7E,0x18,0x18,0x18,0x18,0x18,0x18,0x00}, // T
    {0x66,0x66,0x66,0x66,0x66,0x66,0x3C,0x00}, // U
    {0x66,0x66,0x66,0x66,0x66,0x3C,0x18,0x00}, // V
        {0x63,0x63,0x63,0x6B,0x7F,0x77,0x63,0x00}, // W
    {0x66,0x66,0x3C,0x18,0x3C,0x66,0x66,0x00}, // X
    {0x66,0x66,0x66,0x3C,0x18,0x18,0x18,0x00}, // Y
    {0x7E,0x06,0x0C,0x18,0x30,0x60,0x7E,0x00}, // Z
    {0x3C,0x30,0x30,0x30,0x30,0x30,0x3C,0x00}, // [
    {0x80,0x40,0x20,0x10,0x08,0x04,0x02,0x00}, // backslash
    {0x3C,0x0C,0x0C,0x0C,0x0C,0x0C,0x3C,0x00}, // ]
    {0x18,0x3C,0x66,0x00,0x00,0x00,0x00,0x00}, // ^
    {0x00,0x00,0x00,0x00,0x00,0x00,0x7E,0x00}, // _
    {0x30,0x18,0x0C,0x00,0x00,0x00,0x00,0x00}, // `
    {0x00,0x00,0x3C,0x06,0x3E,0x66,0x3E,0x00}, // a
    {0x60,0x60,0x7C,0x66,0x66,0x66,0x7C,0x00}, // b
    {0x00,0x00,0x3C,0x66,0x60,0x66,0x3C,0x00}, // c
    {0x06,0x06,0x3E,0x66,0x66,0x66,0x3E,0x00}, // d
    {0x00,0x00,0x3C,0x66,0x7E,0x60,0x3C,0x00}, // e
    {0x1C,0x30,0x30,0x7C,0x30,0x30,0x30,0x00}, // f
    {0x00,0x00,0x3E,0x66,0x66,0x3E,0x06,0x3C}, // g
    {0x60,0x60,0x7C,0x66,0x66,0x66,0x66,0x00}, // h
    {0x18,0x00,0x38,0x18,0x18,0x18,0x3C,0x00}, // i
    {0x0C,0x00,0x0C,0x0C,0x0C,0x0C,0x6C,0x38}, // j
    {0x60,0x60,0x66,0x6C,0x78,0x6C,0x66,0x00}, // k
    {0x38,0x18,0x18,0x18,0x18,0x18,0x3C,0x00}, // l
    {0x00,0x00,0x76,0x7F,0x6B,0x6B,0x63,0x00}, // m
    {0x00,0x00,0x7C,0x66,0x66,0x66,0x66,0x00}, // n
    {0x00,0x00,0x3C,0x66,0x66,0x66,0x3C,0x00}, // o
    {0x00,0x00,0x7C,0x66,0x66,0x7C,0x60,0x60}, // p
    {0x00,0x00,0x3E,0x66,0x66,0x3E,0x06,0x06}, // q
    {0x00,0x00,0x7C,0x66,0x60,0x60,0x60,0x00}, // r
    {0x00,0x00,0x3E,0x60,0x3C,0x06,0x7C,0x00}, // s
    {0x30,0x30,0x7C,0x30,0x30,0x30,0x1C,0x00}, // t
    {0x00,0x00,0x66,0x66,0x66,0x66,0x3E,0x00}, // u
    {0x00,0x00,0x66,0x66,0x66,0x3C,0x18,0x00}, // v
    {0x00,0x00,0x63,0x6B,0x6B,0x7F,0x36,0x00}, // w
    {0x00,0x00,0x66,0x3C,0x18,0x3C,0x66,0x00}, // x
    {0x00,0x00,0x66,0x66,0x66,0x3E,0x06,0x3C}, // y
    {0x00,0x00,0x7E,0x0C,0x18,0x30,0x7E,0x00}, // z
    {0x0C,0x18,0x18,0x30,0x18,0x18,0x0C,0x00}, // {
    {0x18,0x18,0x18,0x18,0x18,0x18,0x18,0x00}, // |
    {0x30,0x18,0x18,0x0C,0x18,0x18,0x30,0x00}, // }
    {0x00,0x00,0x32,0x7E,0x4C,0x00,0x00,0x00}, // ~
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}, // 127 DEL
};

// ============================================
// 初始化：从 Multiboot 获取帧缓冲信息
// ============================================
void VGA::init() {
    MultibootInfo* mb = (MultibootInfo*)multiboot_info_ptr;

    // 检查 Multiboot 是否提供了 framebuffer 信息（flags bit 12）
    if (mb && (mb->flags & (1 << 12))) {
        fb_addr   = (uint32_t)(mb->framebuffer_addr & 0xFFFFFFFF);
        fb_pitch  = mb->framebuffer_pitch;
        fb_width  = mb->framebuffer_width;
        fb_height = mb->framebuffer_height;
        fb_bpp    = mb->framebuffer_bpp;

        // 安全限制：不超过缓冲区大小
        if (fb_width > 640) fb_width = 640;
        if (fb_height > 480) fb_height = 480;
    } else {
        // 回退到 VGA 模式 13h (320x200)
        fb_addr   = 0xA0000;
        fb_pitch  = 320;
        fb_width  = 320;
        fb_height = 200;
        fb_bpp    = 8;

        // 手动设置 VGA 模式 13h
        outb(0x3C2, 0x63);
        outb(0x3C4, 0x00); outb(0x3C5, 0x03);
        outb(0x3C4, 0x01); outb(0x3C5, 0x01);
        outb(0x3C4, 0x02); outb(0x3C5, 0x0F);
        outb(0x3C4, 0x03); outb(0x3C5, 0x00);
        outb(0x3C4, 0x04); outb(0x3C5, 0x0E);
        outb(0x3D4, 0x11);
        uint8_t cr11 = inb(0x3D5);
        outb(0x3D5, cr11 & 0x7F);
        static const uint8_t crtc[25] = {
            0x5F,0x4F,0x50,0x82,0x54,0x80,0xBF,0x1F,
            0x00,0x41,0x00,0x00,0x00,0x00,0x00,0x00,
            0x9C,0x0E,0x8F,0x28,0x40,0x96,0xB9,0xA3,0xFF
        };
        for (int i = 0; i < 25; i++) {
            outb(0x3D4, (uint8_t)i);
            outb(0x3D5, crtc[i]);
        }
        static const uint8_t gc[9] = {0,0,0,0,0,0x40,0x05,0x0F,0xFF};
        for (int i = 0; i < 9; i++) {
            outb(0x3CE, (uint8_t)i);
            outb(0x3CF, gc[i]);
        }
        inb(0x3DA);
        static const uint8_t ac[21] = {
            0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,
            0x41,0x00,0x0F,0x00,0x00
        };
        for (int i = 0; i < 21; i++) {
            inb(0x3DA);
            outb(0x3C0, (uint8_t)i);
            outb(0x3C0, ac[i]);
        }
        inb(0x3DA);
        outb(0x3C0, 0x20);
    }

    init_palette();
    clear(Color::BLACK);
    swap_buffers();
}

// ============================================
// 调色板
// ============================================
void VGA::set_palette(uint8_t index, uint8_t r, uint8_t g, uint8_t b) {
    outb(0x3C8, index);
    outb(0x3C9, r >> 2);
    outb(0x3C9, g >> 2);
    outb(0x3C9, b >> 2);
}

void VGA::init_palette() {
    // 标准 VGA 颜色 (0-15)
    set_palette(0,  0,0,0);           // BLACK
    set_palette(1,  0,0,170);         // BLUE
    set_palette(2,  0,170,0);         // GREEN
    set_palette(3,  0,170,170);       // CYAN
    set_palette(4,  200,0,0);         // RED
    set_palette(5,  170,0,170);       // MAGENTA
    set_palette(6,  170,85,0);        // BROWN
    set_palette(7,  192,192,192);     // LIGHT_GRAY
    set_palette(8,  128,128,128);     // DARK_GRAY
    set_palette(9,  100,140,255);     // LIGHT_BLUE
    set_palette(10, 85,255,85);       // LIGHT_GREEN
    set_palette(11, 85,255,255);      // LIGHT_CYAN
    set_palette(12, 255,85,85);       // LIGHT_RED
    set_palette(13, 255,85,255);      // PINK
    set_palette(14, 255,255,85);      // YELLOW
    set_palette(15, 255,255,255);     // WHITE

    // 扩展颜色 (16-45) - 现有定义
    set_palette(16, 0,0,80);          // DARK_BLUE
    set_palette(17, 58,110,165);      // SKY_BLUE
    set_palette(18, 255,165,0);       // ORANGE
    set_palette(19, 0,82,164);        // TITLE_BLUE
    set_palette(20, 16,132,208);      // TITLE_BLUE2
    set_palette(21, 0,120,120);       // DESKTOP_TEAL
    set_palette(22, 28,28,28);        // TASKBAR_DARK
    set_palette(23, 48,48,48);        // TASKBAR_MID
    set_palette(24, 212,208,200);     // BTN_FACE
    set_palette(25, 240,240,240);     // BTN_LIGHT
    set_palette(26, 128,128,128);     // BTN_SHADOW
    set_palette(27, 245,245,245);     // WIN_BG
    set_palette(28, 50,100,200);      // MENU_HI
    set_palette(29, 0,90,158);        // DESKTOP_BG1
    set_palette(30, 45,125,176);      // DESKTOP_BG2
    set_palette(31, 200,200,200);     // SCROLLBAR
    set_palette(32, 40,40,40);        // SHADOW
    set_palette(33, 200,50,50);       // CLOSE_RED
    set_palette(34, 240,80,80);       // CLOSE_RED_HI
    set_palette(35, 160,160,160);     // MIN_GRAY
    set_palette(36, 100,100,100);     // TEXT_GRAY
    set_palette(37, 64,64,64);        // BORDER_DARK
    set_palette(38, 10,100,180);      // GRADIENT1
    set_palette(39, 30,120,200);      // GRADIENT2
    set_palette(40, 50,140,210);      // GRADIENT3
    set_palette(41, 80,160,220);      // GRADIENT4
    set_palette(42, 0,120,215);       // ACCENT
    set_palette(43, 30,80,180);       // ICON_BLUE
    set_palette(44, 50,160,50);       // ICON_GREEN
    set_palette(45, 220,200,50);      // ICON_YELLOW

    // macOS 风格颜色 (46-63) - 新增
    set_palette(46, 240, 240, 245);   // MACOS_BG_LIGHT
    set_palette(47, 200, 210, 220);   // MACOS_GRAY
    set_palette(48, 100, 140, 200);   // MACOS_BLUE
    set_palette(49, 240, 100, 100);   // MACOS_RED
    set_palette(50, 100, 200, 100);   // MACOS_GREEN
    set_palette(51, 255, 200, 60);    // MACOS_YELLOW
    set_palette(52, 200, 100, 200);   // MACOS_PURPLE
    set_palette(53, 100, 200, 200);   // MACOS_CYAN
    set_palette(54, 240, 130, 80);    // MACOS_ORANGE
    set_palette(55, 220, 80, 140);    // MACOS_PINK
}

// ============================================
// 像素操作
// ============================================
void VGA::set_pixel(int x, int y, uint8_t color) {
    if (x >= 0 && x < fb_width && y >= 0 && y < fb_height)
        back_buffer[y * fb_width + x] = color;
}

uint8_t VGA::get_pixel(int x, int y) {
    if (x >= 0 && x < fb_width && y >= 0 && y < fb_height)
        return back_buffer[y * fb_width + x];
    return 0;
}

void VGA::clear(uint8_t color) {
    int total = fb_width * fb_height;
    // 用 uint32_t 加速填充
    uint32_t fill = color | (color << 8) | (color << 16) | (color << 24);
    uint32_t* buf = (uint32_t*)back_buffer;
    for (int i = 0; i < total / 4; i++)
        buf[i] = fill;
    // 剩余字节
    for (int i = (total / 4) * 4; i < total; i++)
        back_buffer[i] = color;
}

// ============================================
// 图形基元
// ============================================
void VGA::fill_rect(int x, int y, int w, int h, uint8_t color) {
    // 裁剪
    int x1 = x, y1 = y, x2 = x + w, y2 = y + h;
    if (x1 < 0) x1 = 0;
    if (y1 < 0) y1 = 0;
    if (x2 > fb_width) x2 = fb_width;
    if (y2 > fb_height) y2 = fb_height;
    for (int j = y1; j < y2; j++)
        for (int i = x1; i < x2; i++)
            back_buffer[j * fb_width + i] = color;
}

void VGA::draw_hline(int x, int y, int w, uint8_t color) {
    for (int i = x; i < x + w; i++) set_pixel(i, y, color);
}

void VGA::draw_vline(int x, int y, int h, uint8_t color) {
    for (int j = y; j < y + h; j++) set_pixel(x, j, color);
}

void VGA::draw_rect(int x, int y, int w, int h, uint8_t color) {
    draw_hline(x, y, w, color);
    draw_hline(x, y + h - 1, w, color);
    draw_vline(x, y, h, color);
    draw_vline(x + w - 1, y, h, color);
}

void VGA::draw_line(int x0, int y0, int x1, int y1, uint8_t color) {
    int dx = x1 - x0, dy = y1 - y0;
    int sx = (dx > 0) ? 1 : -1;
    int sy = (dy > 0) ? 1 : -1;
    if (dx < 0) dx = -dx;
    if (dy < 0) dy = -dy;
    int err = dx - dy;
    while (1) {
        set_pixel(x0, y0, color);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 > -dy) { err -= dy; x0 += sx; }
        if (e2 <  dx) { err += dx; y0 += sy; }
    }
}

void VGA::draw_circle(int cx, int cy, int r, uint8_t color) {
    int x = 0, y = r, d = 3 - 2 * r;
    while (x <= y) {
        set_pixel(cx+x,cy+y,color); set_pixel(cx-x,cy+y,color);
        set_pixel(cx+x,cy-y,color); set_pixel(cx-x,cy-y,color);
        set_pixel(cx+y,cy+x,color); set_pixel(cx-y,cy+x,color);
        set_pixel(cx+y,cy-x,color); set_pixel(cx-y,cy-x,color);
        if (d < 0) d += 4*x+6;
        else { d += 4*(x-y)+10; y--; }
        x++;
    }
}

void VGA::fill_circle(int cx, int cy, int r, uint8_t color) {
    for (int y = -r; y <= r; y++)
        for (int x = -r; x <= r; x++)
            if (x*x + y*y <= r*r)
                set_pixel(cx+x, cy+y, color);
}

// ============================================
// 文字绘制
// ============================================
void VGA::draw_char(int x, int y, char c, uint8_t color) {
    if (c < 0 || c > 127) return;
    const uint8_t* glyph = font8x8[(int)c];
    for (int row = 0; row < 8; row++) {
        uint8_t bits = glyph[row];
        for (int col = 0; col < 8; col++)
            if (bits & (0x80 >> col))
                set_pixel(x+col, y+row, color);
    }
}

void VGA::draw_char_bg(int x, int y, char c, uint8_t fg, uint8_t bg) {
    if (c < 0 || c > 127) return;
    const uint8_t* glyph = font8x8[(int)c];
    for (int row = 0; row < 8; row++) {
        uint8_t bits = glyph[row];
        for (int col = 0; col < 8; col++)
            set_pixel(x+col, y+row, (bits & (0x80>>col)) ? fg : bg);
    }
}

void VGA::draw_string(int x, int y, const char* str, uint8_t color) {
    int cx = x;
    for (int i = 0; str[i]; i++) {
        if (str[i] == '\n') { cx = x; y += 10; continue; }
        draw_char(cx, y, str[i], color);
        cx += 8;
    }
}

void VGA::draw_string_bg(int x, int y, const char* str, uint8_t fg, uint8_t bg) {
    int cx = x;
    for (int i = 0; str[i]; i++) {
        if (str[i] == '\n') { cx = x; y += 10; continue; }
        draw_char_bg(cx, y, str[i], fg, bg);
        cx += 8;
    }
}

// ============================================
// 帧缓冲交换
// ============================================
void VGA::swap_buffers() {
    volatile uint8_t* fb = (volatile uint8_t*)fb_addr;

    if ((int)fb_pitch == fb_width) {
        // pitch == width，整块拷贝
        const uint32_t* src = (const uint32_t*)back_buffer;
        volatile uint32_t* dst = (volatile uint32_t*)fb;
        int count = (fb_width * fb_height) / 4;
        for (int i = 0; i < count; i++)
            dst[i] = src[i];
    } else {
        // pitch != width，逐行拷贝
        for (int y = 0; y < fb_height; y++) {
            const uint8_t* src_row = &back_buffer[y * fb_width];
            volatile uint8_t* dst_row = &fb[y * fb_pitch];
            const uint32_t* s32 = (const uint32_t*)src_row;
            volatile uint32_t* d32 = (volatile uint32_t*)dst_row;
            int count = fb_width / 4;
            for (int i = 0; i < count; i++)
                d32[i] = s32[i];
            // 剩余字节
            for (int i = count * 4; i < fb_width; i++)
                dst_row[i] = src_row[i];
        }
    }
}

// ============================================
// 鼠标光标
// ============================================
void VGA::draw_cursor(int x, int y) {
    static const uint8_t cursor_mask[16] = {
        0b10000000,
        0b11000000,
        0b11100000,
        0b11110000,
        0b11111000,
        0b11111100,
        0b11111110,
        0b11111111,
        0b11111100,
        0b11111100,
        0b11001100,
        0b10000110,
        0b00000110,
        0b00000011,
        0b00000011,
        0b00000000,
    };
    static const uint8_t cursor_fill[16] = {
        0b00000000,
        0b01000000,
        0b01100000,
        0b01110000,
        0b01111000,
        0b01111100,
        0b01111110,
        0b01111100,
        0b01111000,
        0b01101000,
        0b01000100,
        0b00000100,
        0b00000010,
        0b00000010,
        0b00000000,
        0b00000000,
    };
    for (int row = 0; row < 16; row++) {
        for (int col = 0; col < 8; col++) {
            if (cursor_fill[row] & (0x80 >> col))
                set_pixel(x + col, y + row, Color::WHITE);
            else if (cursor_mask[row] & (0x80 >> col))
                set_pixel(x + col, y + row, Color::BLACK);
        }
    }
}

// ============================================
// macOS 风格增强绘图
// ============================================

// 填充圆角矩形
void VGA::fill_rounded_rect(int x, int y, int w, int h, int radius, uint8_t color) {
    if (radius <= 0) {
        fill_rect(x, y, w, h, color);
        return;
    }
    if (radius > w / 2) radius = w / 2;
    if (radius > h / 2) radius = h / 2;

    // 填充中间矩形
    fill_rect(x + radius, y, w - 2 * radius, h, color);
    fill_rect(x, y + radius, radius, h - 2 * radius, color);
    fill_rect(x + w - radius, y + radius, radius, h - 2 * radius, color);

    // 四个圆角
    for (int dy = 0; dy < radius; dy++) {
        for (int dx = 0; dx < radius; dx++) {
            int dist_sq = dx * dx + dy * dy;
            int r_sq = radius * radius;
            if (dist_sq <= r_sq) {
                // 左上
                set_pixel(x + radius - 1 - dx, y + radius - 1 - dy, color);
                // 右上
                set_pixel(x + w - radius + dx, y + radius - 1 - dy, color);
                // 左下
                set_pixel(x + radius - 1 - dx, y + h - radius + dy, color);
                // 右下
                set_pixel(x + w - radius + dx, y + h - radius + dy, color);
            }
        }
    }
}

// 绘制圆角矩形边框
void VGA::draw_rounded_rect(int x, int y, int w, int h, int radius, uint8_t color) {
    if (radius <= 0) {
        draw_rect(x, y, w, h, color);
        return;
    }
    if (radius > w / 2) radius = w / 2;
    if (radius > h / 2) radius = h / 2;

    // 四条边
    draw_hline(x + radius, y, w - 2 * radius, color);
    draw_hline(x + radius, y + h - 1, w - 2 * radius, color);
    draw_vline(x, y + radius, h - 2 * radius, color);
    draw_vline(x + w - 1, y + radius, h - 2 * radius, color);

    // 四个圆角
    for (int dy = 0; dy < radius; dy++) {
        for (int dx = 0; dx < radius; dx++) {
            int dist_sq = dx * dx + dy * dy;
            int r_sq = radius * radius;
            int r_sq_inner = (radius - 1) * (radius - 1);
            if (dist_sq >= r_sq_inner && dist_sq <= r_sq) {
                set_pixel(x + radius - 1 - dx, y + radius - 1 - dy, color);
                set_pixel(x + w - radius + dx, y + radius - 1 - dy, color);
                set_pixel(x + radius - 1 - dx, y + h - radius + dy, color);
                set_pixel(x + w - radius + dx, y + h - radius + dy, color);
            }
        }
    }
}

// 绘制投影效果
void VGA::draw_shadow(int x, int y, int w, int h, int shadow_size, uint8_t shadow_color) {
    // 右侧投影
    for (int i = 0; i < shadow_size; i++) {
        uint8_t alpha = (i * 255) / shadow_size;
        // 简化：直接绘制，不做真正的 alpha blend（256 色调色板限制）
        draw_vline(x + w + i, y + shadow_size, h - shadow_size, shadow_color);
    }
    // 下侧投影
    for (int i = 0; i < shadow_size; i++) {
        draw_hline(x + shadow_size, y + h + i, w - shadow_size, shadow_color);
    }
}

// 水平渐变填充
void VGA::fill_gradient_h(int x, int y, int w, int h, uint8_t color1, uint8_t color2) {
    for (int i = 0; i < w; i++) {
        // 简化版：在调色板中插值两个颜色
        uint8_t color = (i < w / 2) ? color1 : color2;
        draw_vline(x + i, y, h, color);
    }
}

// 垂直渐变填充
void VGA::fill_gradient_v(int x, int y, int w, int h, uint8_t color1, uint8_t color2) {
    for (int j = 0; j < h; j++) {
        uint8_t color = (j < h / 2) ? color1 : color2;
        draw_hline(x, y + j, w, color);
    }
}