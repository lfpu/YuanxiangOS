// kernel/vga.cpp
#include "graphics/jade_bi_assets.h"
#include "../sdk/include/yuanxiangos/system_brand.h"
#include "vga.h"
#include "port.h"
#include "multiboot.h"
#include "graphics/fonts/ui_font_atlas.h"
#include "graphics/graphics_backend.h"
#include "graphics/corner_cache.h"
#include "memory/physical_memory.h"

namespace {
    static uint32_t* wallpaper_cache=nullptr;
    static int clip_left=0,clip_top=0,clip_right=VGA_MAX_WIDTH,clip_bottom=VGA_MAX_HEIGHT;
    static inline int min_int(int a,int b){return a<b?a:b;}
    static inline int max_int(int a,int b){return a>b?a:b;}
    static inline void copy_pixels(uint32_t* dst,const uint32_t* src,uint32_t count){
        asm volatile("cld; rep movsl" : "+D"(dst), "+S"(src), "+c"(count) : : "memory", "cc");
    }
    static inline void fill_pixels(uint32_t* dst,uint32_t rgb,uint32_t count){
        asm volatile("cld; rep stosl" : "+D"(dst), "+c"(count) : "a"(rgb) : "memory", "cc");
    }
}
// 静态成员
uint32_t VGA::fb_addr = 0xA0000;
uint32_t VGA::fb_pitch = 640;
int VGA::fb_width = 640;
int VGA::fb_height = 480;
uint8_t VGA::fb_bpp = 8;
uint32_t VGA::back_buffer[VGA_MAX_PIXELS];
uint32_t VGA::palette_rgb[256];
uint8_t VGA::red_pos=16,VGA::red_bits=8,VGA::green_pos=8,VGA::green_bits=8,VGA::blue_pos=0,VGA::blue_bits=8;
bool VGA::direct_color=false;
bool VGA::framebuffer_ready=false;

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
namespace {
constexpr uint16_t BOOT_COM1 = 0x3F8;
static void boot_serial_init() {
    outb(BOOT_COM1+1,0); outb(BOOT_COM1+3,0x80);
    outb(BOOT_COM1,1); outb(BOOT_COM1+1,0);
    outb(BOOT_COM1+3,3); outb(BOOT_COM1+2,0xC7);
    outb(BOOT_COM1+4,3);
}
static void boot_char(char c) {
    for(unsigned i=0;i<10000;++i) {
        if(inb(BOOT_COM1+5)&0x20) { outb(BOOT_COM1,static_cast<uint8_t>(c)); break; }
    }
    outb(0xE9,static_cast<uint8_t>(c));
}
static void boot_log(const char* s) {
    while(*s) { if(*s=='\n') boot_char('\r'); boot_char(*s++); }
}
static void boot_hex(uint32_t value) {
    boot_log("0x");
    for(int shift=28;shift>=0;shift-=4) boot_char("0123456789ABCDEF"[(value>>shift)&15]);
}
static void boot_field(const char* name,uint32_t value) {
    boot_log(name); boot_hex(value); boot_log("\n");
}
static void boot_failure(const char* reason) {
    boot_log("[FB] ERROR: "); boot_log(reason);
    boot_log("\n[FB] Safe stop; reboot and select a supported graphics mode.\n");
}
}

void VGA::init() {
    framebuffer_ready=false;
    direct_color=false;
    boot_serial_init();
    boot_log("[FB] Initialising framebuffer\n");
    boot_field("[MB] magic=",multiboot_boot_magic);
    boot_field("[MB] info=",multiboot_info_ptr);
    MultibootInfo* mb = multiboot_boot_magic==0x2BADB002u ? reinterpret_cast<MultibootInfo*>(multiboot_info_ptr) : nullptr;
    if(mb) boot_field("[MB] flags=",mb->flags);
    if(mb&&(mb->flags&(1u<<12))) {
        uint32_t w=mb->framebuffer_width,h=mb->framebuffer_height;
        uint32_t pitch=mb->framebuffer_pitch;
        uint8_t bpp=mb->framebuffer_bpp,type=mb->framebuffer_type;
        uint64_t addr=mb->framebuffer_addr;
        uint32_t bytes=(bpp+7)/8;
        boot_field("[FB] address_hi=",static_cast<uint32_t>(addr>>32));
        boot_field("[FB] address_lo=",static_cast<uint32_t>(addr));
        boot_field("[FB] width=",w);
        boot_field("[FB] height=",h);
        boot_field("[FB] pitch=",pitch);
        boot_field("[FB] bpp=",bpp);
        boot_field("[FB] type=",type);
        if(!addr||addr>0xffffffffull) { boot_failure("Invalid or inaccessible framebuffer address"); return; }
        if(w<320||h<200||w>VGA_MAX_WIDTH||h>VGA_MAX_HEIGHT) { boot_failure("Framebuffer dimensions outside supported range"); return; }
        if(type==1) {
            if(bpp!=15&&bpp!=16&&bpp!=24&&bpp!=32) { boot_failure("Unsupported direct colour depth"); return; }
        } else if(type!=0||bpp!=8) { boot_failure("Unsupported framebuffer type or depth"); return; }
        if(pitch<w*bytes) { boot_failure("Framebuffer pitch smaller than visible row"); return; }
        if(addr+uint64_t(pitch)*h>0x100000000ull) { boot_failure("Framebuffer range exceeds 32-bit address space"); return; }
        if(type==1) {
            red_pos=mb->color_info.rgb.red_position; red_bits=mb->color_info.rgb.red_mask_size;
            green_pos=mb->color_info.rgb.green_position; green_bits=mb->color_info.rgb.green_mask_size;
            blue_pos=mb->color_info.rgb.blue_position; blue_bits=mb->color_info.rgb.blue_mask_size;
            boot_field("[FB] red_position=",red_pos); boot_field("[FB] red_bits=",red_bits);
            boot_field("[FB] green_position=",green_pos); boot_field("[FB] green_bits=",green_bits);
            boot_field("[FB] blue_position=",blue_pos); boot_field("[FB] blue_bits=",blue_bits);
            if(!red_bits||!green_bits||!blue_bits||red_bits>8||green_bits>8||blue_bits>8||red_pos+red_bits>bpp||green_pos+green_bits>bpp||blue_pos+blue_bits>bpp) { boot_failure("Invalid RGB channel positions or widths"); return; }
            uint32_t rm=((1u<<red_bits)-1u)<<red_pos,gm=((1u<<green_bits)-1u)<<green_pos,bm=((1u<<blue_bits)-1u)<<blue_pos;
            if((rm&gm)||(rm&bm)||(gm&bm)) { boot_failure("Overlapping RGB channel masks"); return; }
            direct_color=true;
        }
        fb_addr=static_cast<uint32_t>(addr); fb_pitch=pitch;
        fb_width=static_cast<int>(w); fb_height=static_cast<int>(h); fb_bpp=bpp;
        boot_log("[FB] Accepted bootloader framebuffer without changing video mode\n");
    } else {
        boot_log("[FB] No valid Multiboot framebuffer; using legacy VGA 320x200 fallback\n");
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

    framebuffer_ready=true;
    reset_clip();
    init_palette();
    clear(Color::BLACK);
    swap_buffers();
    boot_field("[FB] active_width=",static_cast<uint32_t>(fb_width));
    boot_field("[FB] active_height=",static_cast<uint32_t>(fb_height));
    boot_field("[FB] active_bpp=",fb_bpp);
    boot_log("[FB] READY\n");
}

// ============================================
// 调色板
// ============================================
void VGA::set_palette(uint8_t index,uint8_t r,uint8_t g,uint8_t b){
    palette_rgb[index]=(uint32_t(r)<<16)|(uint32_t(g)<<8)|uint32_t(b);
    if(framebuffer_ready&&!direct_color){
        outb(0x3C8,index);outb(0x3C9,r>>2);outb(0x3C9,g>>2);outb(0x3C9,b>>2);
    }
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
bool VGA::ready(){return framebuffer_ready;}
bool VGA::true_color(){return direct_color;}
int VGA::bits_per_pixel(){return fb_bpp;}
void VGA::set_rgb(int x,int y,uint32_t rgb){
    if(x>=clip_left&&x<clip_right&&y>=clip_top&&y<clip_bottom&&x<fb_width&&y<fb_height)back_buffer[y*fb_width+x]=rgb&0xffffffu;
}
uint32_t VGA::get_rgb(int x,int y){
    if(x>=0&&x<fb_width&&y>=0&&y<fb_height)return back_buffer[y*fb_width+x];
    return 0;
}
void VGA::set_pixel(int x,int y,uint8_t color){set_rgb(x,y,palette_rgb[color]);}
uint8_t VGA::get_pixel(int x,int y){
    uint32_t rgb=get_rgb(x,y);
    for(int i=0;i<256;++i)if(palette_rgb[i]==rgb)return static_cast<uint8_t>(i);
    return 0;
}
void VGA::clear(uint8_t color){fill_rgb(0,0,fb_width,fb_height,palette_rgb[color]);}
void VGA::fill_rgb(int x,int y,int w,int h,uint32_t rgb){
    if(w<=0||h<=0)return;
    const int x1=max_int(clip_left,x),y1=max_int(clip_top,y);
    const int x2=min_int(clip_right,min_int(fb_width,x+w)),y2=min_int(clip_bottom,min_int(fb_height,y+h));
    if(x1>=x2||y1>=y2)return;
    rgb&=0xffffffu;
    for(int j=y1;j<y2;++j){
        fill_pixels(back_buffer+j*fb_width+x1,rgb,x2-x1);
    }
}
void VGA::fill_rect(int x,int y,int w,int h,uint8_t color){fill_rgb(x,y,w,h,palette_rgb[color]);}
void VGA::blend_pixel(int x,int y,uint32_t rgb,uint8_t alpha){
    if(x<clip_left||y<clip_top||x>=clip_right||y>=clip_bottom||x>=fb_width||y>=fb_height||alpha==0)return;
    uint32_t& dst=back_buffer[y*fb_width+x];
    if(alpha==255){dst=rgb&0xffffffu;return;}
    const uint32_t bg=dst,inv=255u-alpha;
    // Parallel red/blue integer blending. Exact rounded division by 255.
    uint32_t rb=(rgb&0x00ff00ffu)*alpha+(bg&0x00ff00ffu)*inv+0x00800080u;
    rb=(rb+((rb>>8)&0x00ff00ffu))>>8;
    uint32_t g=((rgb>>8)&255u)*alpha+((bg>>8)&255u)*inv+128u;
    g=(g+(g>>8))>>8;
    dst=(rb&0x00ff00ffu)|((g&255u)<<8);
}

void VGA::draw_hline(int x,int y,int w,uint8_t color){
    fill_rect(x,y,w,1,color);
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
int VGA::ui_char_width(char c,bool mono){
    const unsigned ch=static_cast<unsigned char>(c);
    if(!direct_color||mono)return 8;
    return YuanxiangOS::Fonts::SansAdvance[(ch>=32&&ch<=126?ch:63)-32];
}

int VGA::ui_text_width(const char* text,bool mono){
    if(!text)return 0;
    int width=0;
    for(unsigned i=0;i<1024&&text[i];++i)width+=ui_char_width(text[i],mono);
    return width;
}

int VGA::ui_font_height(bool mono){
    return !direct_color?8:mono?YuanxiangOS::Fonts::MonoHeight:YuanxiangOS::Fonts::SansHeight;
}

void VGA::draw_ui_char_rgb(int x,int y,char c,uint32_t rgb,bool mono,int max_width,int max_height){
    unsigned ch=static_cast<unsigned char>(c);
    if(ch<32||ch>126)ch=63;
    if(max_width<=0||max_height<=0)return;
    if(!direct_color){
        for(int py=0;py<8&&py<max_height;++py){
            for(int px=0;px<8&&px<max_width;++px){
                if(font8x8[ch][py]&(0x80u>>px))set_rgb(x+px,y+py,rgb);
            }
        }
        return;
    }
    const int width=mono?YuanxiangOS::Fonts::MonoWidth:YuanxiangOS::Fonts::SansWidth;
    const int height=ui_font_height(mono);
    const uint8_t* glyph=mono?YuanxiangOS::Fonts::MonoCoverage[ch-32]:YuanxiangOS::Fonts::SansCoverage[ch-32];
    for(int py=0;py<height&&py<max_height;++py){
        for(int px=0;px<width&&px<max_width;++px){
            const uint8_t a=glyph[py*width+px];
            if(a)blend_pixel(x+px,y+py,rgb,a);
        }
    }
}

void VGA::draw_ui_char(int x,int y,char c,uint8_t color,bool mono,int max_width,int max_height){
    draw_ui_char_rgb(x,y,c,palette_rgb[color],mono,max_width,max_height);
}

void VGA::draw_char(int x, int y, char c, uint8_t color) {
    if(static_cast<uint8_t>(c)>127)return;
    const uint8_t* glyph = font8x8[(int)c];
    for (int row = 0; row < 8; row++) {
        uint8_t bits = glyph[row];
        for (int col = 0; col < 8; col++)
            if (bits & (0x80 >> col))
                set_pixel(x+col, y+row, color);
    }
}

void VGA::draw_char_bg(int x, int y, char c, uint8_t fg, uint8_t bg) {
    if(static_cast<uint8_t>(c)>127)return;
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
static uint8_t nearest_index(uint32_t rgb,const uint32_t* palette){
    int best=0,bestDist=0x7fffffff;
    for(int i=0;i<256;++i){
        if(palette[i]==rgb)return static_cast<uint8_t>(i);
        int dr=int((rgb>>16)&255)-int((palette[i]>>16)&255);
        int dg=int((rgb>>8)&255)-int((palette[i]>>8)&255);
        int db=int(rgb&255)-int(palette[i]&255);
        int d=dr*dr+dg*dg+db*db;
        if(d<bestDist){bestDist=d;best=i;}
    }
    return static_cast<uint8_t>(best);
}
static uint32_t channel_value(uint32_t value,uint8_t bits,uint8_t position){
    return ((value*((1u<<bits)-1u)+127u)/255u)<<position;
}
void VGA::swap_buffers(){
    present_rect(0,0,fb_width,fb_height);
}

namespace {
    uint32_t stats_pixels=0,stats_bytes=0,stats_calls=0;
}
uint32_t VGA::presented_pixels(){return stats_pixels;}
uint32_t VGA::presented_bytes(){return stats_bytes;}
uint32_t VGA::present_calls(){return stats_calls;}
void VGA::reset_present_stats(){stats_pixels=0;stats_bytes=0;stats_calls=0;}

void VGA::present_rect(int rx,int ry,int rw,int rh){
    if(!framebuffer_ready||rw<=0||rh<=0)return;
    const int x1=rx<0?0:rx,y1=ry<0?0:ry;
    const int64_t right=int64_t(rx)+rw,bottom=int64_t(ry)+rh;
    if(right<=x1||bottom<=y1)return;
    const int x2=right>fb_width?fb_width:static_cast<int>(right);
    const int y2=bottom>fb_height?fb_height:static_cast<int>(bottom);
    if(x1>=x2||y1>=y2)return;
    volatile uint8_t* fb=reinterpret_cast<volatile uint8_t*>(fb_addr);
    const int bytes=(fb_bpp+7)/8;
    const int count=x2-x1;
    const uint32_t pixels=uint32_t(count)*uint32_t(y2-y1);
    stats_pixels+=pixels;
    stats_bytes+=pixels*uint32_t(bytes);
    ++stats_calls;
    if(YuanxiangOS::Graphics::GraphicsBackend::present(back_buffer,fb_width,x1,y1,count,y2-y1))return;
    const bool native32=direct_color&&fb_bpp==32&&red_pos==16&&green_pos==8&&blue_pos==0&&red_bits==8&&green_bits==8&&blue_bits==8;
    for(int y=y1;y<y2;++y){
        volatile uint8_t* dst=fb+uint32_t(y)*fb_pitch+x1*bytes;
        const uint32_t* src=back_buffer+y*fb_width+x1;
        if(!direct_color){
            uint32_t previous=0xffffffffu;
            uint8_t index=0;
            for(int x=0;x<count;++x){
                if(src[x]!=previous){previous=src[x];index=nearest_index(previous,palette_rgb);}
                dst[x]=index;
            }
        }else if(native32&&(reinterpret_cast<uintptr_t>(dst)&3u)==0){
            volatile uint32_t* d=reinterpret_cast<volatile uint32_t*>(dst);
            const uint32_t* s=src;
            uint32_t n=static_cast<uint32_t>(count);
            asm volatile("cld; rep movsl" : "+D"(d), "+S"(s), "+c"(n) : : "memory", "cc");
        }else{
            for(int x=0;x<count;++x){
                const uint32_t c=src[x];
                const uint32_t pixel=native32?c:channel_value((c>>16)&255,red_bits,red_pos)|channel_value((c>>8)&255,green_bits,green_pos)|channel_value(c&255,blue_bits,blue_pos);
                for(int b=0;b<bytes;++b)dst[x*bytes+b]=static_cast<uint8_t>(pixel>>(8*b));
            }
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
void VGA::fill_rounded_rect(int x,int y,int w,int h,int radius,uint8_t color){
    blend_rounded_rect(x,y,w,h,radius,palette_rgb[color],255);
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
void VGA::draw_shadow(int x,int y,int w,int h,int shadow_size,uint8_t shadow_color,bool opaque){
    if(w<=0||h<=0||shadow_size<=0)return;
    if(!direct_color){
        fill_rect(x+w,y+2,2,h,shadow_color);
        fill_rect(x+2,y+h,w,2,shadow_color);
        return;
    }
    int spread=shadow_size>12?12:shadow_size;
    for(int i=spread;i>0;--i){
        uint8_t alpha=static_cast<uint8_t>(3+(spread-i));
        // Shadow pixels beneath the opaque window interior are never visible.
        // Render only the surrounding strips, retaining rounded corner coverage.
        const int saved_left=clip_left,saved_top=clip_top;
        const int saved_right=clip_right,saved_bottom=clip_bottom;
        const int sx=x-i,sy=y-i+4,sw=w+2*i,sh=h+2*i;
        // Preserve every visible antialiased corner while skipping hidden shadow interior.
        const int rim=13;
        const int middle_top=y+rim,middle_bottom=y+h-rim;
        if(!opaque||middle_top>=middle_bottom||w<=2*rim){
            blend_rounded_rect(sx,sy,sw,sh,12+i,0x101018,alpha);
        }else{
            const int strips[4][4]={
                {sx,sy,sx+sw,middle_top},
                {sx,middle_bottom,sx+sw,sy+sh},
                {sx,middle_top,x+rim,middle_bottom},
                {x+w-rim,middle_top,sx+sw,middle_bottom}
            };
            for(int k=0;k<4;++k){
                clip_left=max_int(saved_left,strips[k][0]);
                clip_top=max_int(saved_top,strips[k][1]);
                clip_right=min_int(saved_right,strips[k][2]);
                clip_bottom=min_int(saved_bottom,strips[k][3]);
                blend_rounded_rect(sx,sy,sw,sh,12+i,0x101018,alpha);
            }
            clip_left=saved_left;clip_top=saved_top;
            clip_right=saved_right;clip_bottom=saved_bottom;
        }
    }
}

// Continuous RGB gradients, with indexed-mode fallback handled at presentation.
static uint32_t mix_rgb(uint32_t a,uint32_t b,int t){
    uint32_t r=(((a>>16)&255)*(256-t)+((b>>16)&255)*t)>>8;
    uint32_t g=(((a>>8)&255)*(256-t)+((b>>8)&255)*t)>>8;
    uint32_t bl=((a&255)*(256-t)+(b&255)*t)>>8;
    return (r<<16)|(g<<8)|bl;
}
void VGA::fill_gradient_h(int x,int y,int w,int h,uint8_t a,uint8_t b){
    if(w<=0||h<=0)return;
    for(int i=0;i<w;++i)fill_rgb(x+i,y,1,h,mix_rgb(palette_rgb[a],palette_rgb[b],i*256/(w>1?w-1:1)));
}
void VGA::fill_gradient_v(int x,int y,int w,int h,uint8_t a,uint8_t b){
    if(w<=0||h<=0)return;
    for(int i=0;i<h;++i)fill_rgb(x,y+i,w,1,mix_rgb(palette_rgb[a],palette_rgb[b],i*256/(h>1?h-1:1)));
}

// Rounded rectangles with 4x4 subpixel coverage at the corners.
void VGA::blend_rounded_rect(int x,int y,int w,int h,int radius,uint32_t rgb,uint8_t alpha){
    if(w<=0||h<=0||!alpha)return;
    if(radius<0)radius=0;
    if(radius>w/2)radius=w/2;
    if(radius>h/2)radius=h/2;
    if(alpha==255&&radius==0){fill_rgb(x,y,w,h,rgb);return;}
    int x1=max_int(clip_left,x),y1=max_int(clip_top,y);
    int x2=min_int(clip_right,x+w),y2=min_int(clip_bottom,y+h);
    if(x1>=x2||y1>=y2)return;
    for(int py=y1;py<y2;++py){
        const int ly=py-y;
        if(alpha==255&&ly>=radius&&ly<h-radius){
            fill_pixels(back_buffer+py*fb_width+x1,rgb&0xffffffu,x2-x1);
            continue;
        }
        const bool edgeRow=ly<radius||ly>=h-radius;
        const int solidLeft=edgeRow?max_int(x1,x+radius):x1;
        const int solidRight=edgeRow?min_int(x2,x+w-radius):x2;
        if(solidLeft<solidRight){
            uint32_t* dst=back_buffer+py*fb_width+solidLeft;
            if(alpha==255){
                fill_pixels(dst,rgb&0xffffffu,solidRight-solidLeft);
            }else{
                const uint32_t inv=255u-alpha;
                const uint32_t foregroundRB=(rgb&0x00ff00ffu)*alpha+0x00800080u;
                const uint32_t foregroundG=((rgb>>8)&255u)*alpha+128u;
                for(int px=solidLeft;px<solidRight;++px,++dst){
                    const uint32_t bg=*dst;
                    uint32_t rb=foregroundRB+(bg&0x00ff00ffu)*inv;
                    rb=(rb+((rb>>8)&0x00ff00ffu))>>8;
                    uint32_t g=foregroundG+((bg>>8)&255u)*inv;
                    g=(g+(g>>8))>>8;
                    *dst=(rb&0x00ff00ffu)|((g&255u)<<8);
                }
            }
        }
        if(edgeRow){
            for(int px=x1;px<min_int(x2,x+radius);++px){
                const int cy=ly<radius?radius:h-radius;
                const int covered=YuanxiangOS::Graphics::CornerCache::get(radius,px-x-radius,ly-cy);
                if(covered)blend_pixel(px,py,rgb,static_cast<uint8_t>((alpha*covered+8)/16));
            }
            for(int px=max_int(x1,x+w-radius);px<x2;++px){
                const int cy=ly<radius?radius:h-radius;
                const int covered=YuanxiangOS::Graphics::CornerCache::get(radius,px-x-w+radius,ly-cy);
                if(covered)blend_pixel(px,py,rgb,static_cast<uint8_t>((alpha*covered+8)/16));
            }
        }
    }
}

// Yuanxiang v0.4 Jade Bi presentation. Existing framebuffer API is unchanged.
void VGA::draw_logo(int x,int y,int size,uint32_t rgb){
    if(!framebuffer_ready||size<8)return;
    using namespace YuanxiangOS::BrandAssets;
    const uint32_t* asset=JadeBiJade;
    if(rgb==0x97b19fu)asset=JadeBiJade;
    else if((((rgb>>16)&255u)+((rgb>>8)&255u)+(rgb&255u))<384u)asset=JadeBiInk;
    else asset=JadeBiIvory;
    for(int py=max_int(0,clip_top-y);py<min_int(size,clip_bottom-y);++py){
        const int sy=py*JadeBiSize/size;
        for(int px=max_int(0,clip_left-x);px<min_int(size,clip_right-x);++px){
            const int sx=px*JadeBiSize/size;
            const uint32_t p=asset[sy*JadeBiSize+sx];
            if(p>>24)blend_pixel(x+px,y+py,p&0xffffffu,static_cast<uint8_t>(p>>24));
        }
    }
}
void VGA::show_boot_logo(){
    if(!framebuffer_ready)return;
    fill_rgb(0,0,fb_width,fb_height,0x171e1b);
    const int size=min_int(256,min_int(fb_width/3,fb_height/3));
    const int logo_y=(fb_height-size)/2;
    draw_logo((fb_width-size)/2,logo_y,size,0x97b19f);
    const char* slogan=YUANXIANGOS_PRODUCT_SLOGAN;
    int x=(fb_width-ui_text_width(slogan))/2;
    const int y=logo_y+size+12;
    for(unsigned i=0;slogan[i];++i){
        draw_ui_char_rgb(x,y,slogan[i],0xe7e2d4u,false,16,ui_font_height());
        x+=ui_char_width(slogan[i]);
    }
    swap_buffers();
}

// Software composition clipping and optional immutable wallpaper cache.
void VGA::set_clip(int x,int y,int w,int h){
    clip_left=max_int(0,min_int(x,fb_width));
    clip_top=max_int(0,min_int(y,fb_height));
    const int64_t right=int64_t(x)+w,bottom=int64_t(y)+h;
    clip_right=right>fb_width?fb_width:right<clip_left?clip_left:static_cast<int>(right);
    clip_bottom=bottom>fb_height?fb_height:bottom<clip_top?clip_top:static_cast<int>(bottom);
    if(w<=0||h<=0){clip_right=clip_left;clip_bottom=clip_top;}
}

void VGA::reset_clip(){
    clip_left=0;clip_top=0;clip_right=fb_width;clip_bottom=fb_height;
}

bool VGA::cache_wallpaper(){
    using namespace YuanxiangOS::Memory;
    if(!framebuffer_ready||!PhysicalMemory::ready())return false;
    if(wallpaper_cache){
        copy_pixels(wallpaper_cache,back_buffer,uint32_t(fb_width)*fb_height);
        return true;
    }
    const uint32_t pixels=uint32_t(fb_width)*fb_height;
    const uint32_t pages=(pixels*sizeof(uint32_t)+PageSize-1)/PageSize;
    // Keep at least 8 MiB of free physical memory for applications and paging.
    if(PhysicalMemory::stats().free_pages<pages+2048u)return false;
    const uintptr_t address=PhysicalMemory::allocate(pages);
    if(!address)return false;
    wallpaper_cache=reinterpret_cast<uint32_t*>(address);
    copy_pixels(wallpaper_cache,back_buffer,pixels);
    return true;
}

bool VGA::restore_wallpaper(){
    if(!wallpaper_cache)return false;
    const int x1=max_int(0,clip_left),y1=max_int(0,clip_top);
    const int x2=min_int(fb_width,clip_right),y2=min_int(fb_height,clip_bottom);
    if(x1>=x2||y1>=y2)return true;
    for(int y=y1;y<y2;++y){
        const uint32_t offset=uint32_t(y)*fb_width+x1;
        copy_pixels(back_buffer+offset,wallpaper_cache+offset,x2-x1);
    }
    return true;
}

// Software cursor save-under. The compositor must hide the cursor before
// changing scene pixels. All operations execute in kernel main context.
namespace {
    static uint32_t cursor_under[8*16];
    static int cursor_x=0,cursor_y=0;
    static bool cursor_visible=false;
}

void VGA::hide_cursor(){
    if(!cursor_visible)return;
    for(int py=0;py<16;++py){
        for(int px=0;px<8;++px){
            set_rgb(cursor_x+px,cursor_y+py,cursor_under[py*8+px]);
        }
    }
    cursor_visible=false;
}

void VGA::show_cursor(int x,int y){
    if(cursor_visible)hide_cursor();
    cursor_x=x;cursor_y=y;
    for(int py=0;py<16;++py){
        for(int px=0;px<8;++px){
            cursor_under[py*8+px]=get_rgb(x+px,y+py);
        }
    }
    draw_cursor(x,y);
    cursor_visible=true;
}

void VGA::move_cursor(int x,int y){
    if(cursor_visible&&cursor_x==x&&cursor_y==y)return;
    const bool had=cursor_visible;
    const int old_x=cursor_x,old_y=cursor_y;
    reset_clip();
    hide_cursor();
    // Draw the new cursor before presenting either region, so overlapping
    // old and new rectangles contain the final composed pixels.
    show_cursor(x,y);
    if(had&&YuanxiangOS::Graphics::GraphicsBackend::info().kind==YuanxiangOS::Graphics::BackendKind::VBEPageFlip){
        // One page flip per cursor update: both old and new cursor regions
        // must become visible together rather than as two separate frames.
        const int left=min_int(old_x,x),top=min_int(old_y,y);
        const int right=max_int(old_x,x)+8,bottom=max_int(old_y,y)+16;
        present_rect(left,top,right-left,bottom-top);
    }else{
        if(had)present_rect(old_x,old_y,8,16);
        present_rect(x,y,8,16);
    }
}

bool VGA::capture_rgb(int x,int y,int w,int h,uint32_t* output){
    if(!output||x<0||y<0||w<=0||h<=0||x>=fb_width||y>=fb_height||w>fb_width-x||h>fb_height-y)return false;
    if(x<clip_left||y<clip_top||x+w>clip_right||y+h>clip_bottom)return false;
    for(int row=0;row<h;++row){
        copy_pixels(output+row*w,back_buffer+(y+row)*fb_width+x,w);
    }
    return true;
}

void VGA::blit_rgb(int x,int y,int w,int h,const uint32_t* pixels,int stride){
    if(!pixels||w<=0||h<=0||stride<w)return;
    const int x1=max_int(clip_left,x),y1=max_int(clip_top,y);
    const int x2=min_int(clip_right,x+w),y2=min_int(clip_bottom,y+h);
    if(x1>=x2||y1>=y2)return;
    for(int row=y1;row<y2;++row){
        copy_pixels(back_buffer+row*fb_width+x1,pixels+(row-y)*stride+x1-x,x2-x1);
    }
}

void VGA::get_clip(int& x,int& y,int& w,int& h){
    x=clip_left;y=clip_top;
    w=clip_right-clip_left;h=clip_bottom-clip_top;
}

uintptr_t VGA::framebuffer_address(){return fb_addr;}
int VGA::framebuffer_pitch(){return fb_pitch;}
bool VGA::native_rgb32(){return direct_color&&fb_bpp==32&&red_pos==16&&green_pos==8&&blue_pos==0&&red_bits==8&&green_bits==8&&blue_bits==8;}
