#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
#include <string>
#include <algorithm>
#include <cstdint>

// Substitute only clock and hardware output boundaries. The production
// Presenter, texture assets, motion timeline and rasterizer remain unchanged.
namespace Fixture {
    uint64_t now = 0;
    bool clock_ready = true;
    bool framebuffer_ready = true;
    bool direct_color = true;
    constexpr int W = 640, H = 480;
    unsigned presents = 0, ready_calls = 0;
    std::vector<uint32_t> pixels(W * H);
    std::string text;
    void reset() {
        now = 0;
        clock_ready = framebuffer_ready = direct_color = true;
        presents = ready_calls = 0;
        std::fill(pixels.begin(), pixels.end(), 0xabcdefu);
        text.clear();
    }
}
#define YUANXIANGOS_BOOT_PRESENTATION_CLOCK_H
namespace YuanxiangOS::BootPresentation {
class PresentationClock {
public:
    bool initialize() { return Fixture::clock_ready; }
    bool available() const { return Fixture::clock_ready; }
    bool early_counter_available() const { return Fixture::clock_ready; }
    void observe_early_ticks() {}
    void use_runtime_clock() { Fixture::clock_ready = true; }
    uint64_t milliseconds() { return Fixture::now; }
};
}
static uint8_t inb(uint16_t) { return 0x20; }
static void outb(uint16_t, uint8_t) {}
#include "../../kernel/graphics/boot_presentation.h"
using namespace YuanxiangOS::BootPresentation;

int VGA::width() { return Fixture::W; }
int VGA::height() { return Fixture::H; }
bool VGA::ready() { ++Fixture::ready_calls; return Fixture::framebuffer_ready; }
bool VGA::true_color() { return Fixture::direct_color; }
void VGA::reset_clip() {}
int VGA::ui_char_width(char, bool) { return 8; }
int VGA::ui_text_width(const char* text, bool) { return static_cast<int>(std::strlen(text)) * 8; }
int VGA::ui_font_height(bool) { return 16; }
void VGA::fill_rgb(int x,int y,int w,int h,uint32_t rgb) {
    assert(x >= 0 && y >= 0 && w >= 0 && h >= 0);
    assert(x+w <= width() && y+h <= height());
    for (int row=y; row<y+h; ++row)
        std::fill_n(Fixture::pixels.begin()+row*width()+x,w,rgb);
}
void VGA::blend_pixel(int x,int y,uint32_t rgb,uint8_t alpha) {
    assert(x >= 0 && y >= 0 && x < width() && y < height());
    auto& p = Fixture::pixels[y*width()+x];
    p = Motion::mix(p,rgb,alpha);
}
void VGA::draw_ui_char_rgb(int x,int y,char c,uint32_t rgb,bool,int,int) {
    Fixture::text += c;
    if (x>=0 && x<width() && y>=0 && y<height()) blend_pixel(x,y,rgb,255);
}
void VGA::swap_buffers() { ++Fixture::presents; }
void VGA::present_rect(int x,int y,int w,int h) {
    assert(x>=0 && y>=0 && w>=0 && h>=0 && x+w<=width() && y+h<=height());
    ++Fixture::presents;
}

static void advance(Presenter& presenter,uint64_t now,const char* status=nullptr) {
    Fixture::now = now;
    presenter.step(status);
}
static std::vector<uint32_t> logo_crop() {
    constexpr int size=Fixture::H/3;
    constexpr int x=(Fixture::W-size)/2, y=(Fixture::H-size)/2;
    std::vector<uint32_t> result;
    for(int py=0;py<size;++py)
        for(int px=0;px<size;++px)
            result.push_back(Fixture::pixels[(y+py)*Fixture::W+x+px]);
    return result;
}

int main() {
    Fixture::reset();
    Presenter p;
    p.begin(true);
    assert(p.frame_count()==1);
    for (auto pixel : Fixture::pixels) assert(pixel==0);
    advance(p,1200,"Memory initialized");
    auto rising=Fixture::pixels;
    advance(p,1800);
    assert(Fixture::pixels!=rising);
    advance(p,2800);
    auto settled=logo_crop();
    advance(p,3200);
    assert(logo_crop()==settled);
    Fixture::text.clear();
    advance(p,4000);
    assert(Fixture::text.find(YUANXIANGOS_PRODUCT_SLOGAN)!=std::string::npos);
    assert(logo_crop()==settled);
    advance(p,11500);
    assert(logo_crop()!=settled);
    advance(p,34000);
    assert(logo_crop()==settled);
    puts("PASS: actual texture rotation, wraparound, rise and slogan rendering");
    p.finish();
    auto frames=p.frame_count();
    advance(p,41500);
    assert(p.frame_count()==frames);
    puts("PASS: immediate handoff terminates presentation");
    Fixture::reset();
    Presenter failed;
    failed.begin(true);
    advance(failed,1800);
    auto frozen=logo_crop();
    Fixture::text.clear();
    failed.failure("Boot failed");
    assert(logo_crop()==frozen);
    assert(Fixture::text.find("Boot failed")!=std::string::npos);
    auto failed_pixels=Fixture::pixels;
    advance(failed,11500);
    assert(Fixture::pixels==failed_pixels);
    puts("PASS: error freezes actual frame and displays diagnostics");
    Fixture::reset();
    Presenter reduced;
    reduced.begin(true,true);
    auto static_logo=logo_crop();
    assert(static_logo==settled);
    advance(reduced,11500);
    assert(logo_crop()==static_logo);
    puts("PASS: reduced motion static fallback");
    Fixture::reset();
    Fixture::direct_color=false;
    Presenter indexed;
    indexed.begin(true);
    assert(logo_crop()==settled);
    advance(indexed,11500);
    assert(logo_crop()==settled);
    puts("PASS: indexed framebuffer static fallback");
    Fixture::reset();
    Presenter headless;
    headless.begin(false);
    advance(headless,11500);
    headless.finish();
    assert(Fixture::ready_calls==0);
    assert(Fixture::presents==0);
    puts("PASS: Headless never enters framebuffer path");
    Fixture::reset();
    Fixture::clock_ready=false;
    Presenter deferred;
    deferred.begin(true);
    advance(deferred,1200);
    assert(deferred.frame_count()==1);
    deferred.runtime_clock_ready();
    advance(deferred,1800);
    assert(deferred.frame_count()==2);
    puts("PASS: deferred clock availability without waiting");
    Fixture::reset();
    Presenter hooked;
    hooked.begin(true);
    attach_checkpoint([](void* ctx, const char* status) {
        static_cast<Presenter*>(ctx)->step(status);
    },&hooked);
    Fixture::now=1800;
    checkpoint("Observed boot work");
    assert(hooked.frame_count()==2);
    detach_checkpoint();
    Fixture::now=2800;
    checkpoint("Detached callback");
    assert(hooked.frame_count()==2);
    hooked.finish();
    puts("PASS: cooperative checkpoint attachment and detachment");
    puts("PASS: all production Presenter host framebuffer tests");
    return 0;
}
