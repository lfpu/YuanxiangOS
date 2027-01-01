#include "../../kernel/graphics/wallpaper_scene.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
using namespace YuanxiangOS::Graphics::Wallpaper;

int main(){
    constexpr uint64_t second=1000000000ULL;
    MotionPolicy p;
    assert(p.overloaded());
    p.sample_load(0,0,0);
    for(unsigned i=1;i<=3;++i)p.sample_load(i*second,i*second*8/10,0);
    assert(!p.overloaded());
    assert(!p.advance(3000,false,true,false));
    assert(!p.advance(3099,false,true,false));
    assert(p.advance(3100,false,true,false));
    assert(p.phase()==100);
    assert(!p.advance(3150,false,true,false));
    puts("PASS: idle recovery and 10 FPS frame cap");
    p.sample_load(4*second,25*second/10,0);
    assert(p.overloaded());
    assert(!p.advance(4000,false,true,false));
    assert(p.phase()==100);
    for(unsigned i=1;i<=3;++i)p.sample_load((4+i)*second,(25*second/10)+(i*second*8/10),0);
    assert(!p.overloaded());
    assert(!p.advance(7000,false,true,false));
    assert(p.advance(7100,false,true,false));
    assert(p.phase()==200);
    assert(p.advance(9000,false,true,false));
    assert(p.phase()==450);
    puts("PASS: high-load suspension, hysteresis and bounded resume");
    p.mode=Mode::LowPower;
    assert(!p.advance(9100,false,true,false));
    p.mode=Mode::Static;
    assert(!p.advance(9200,false,true,false));
    p.mode=Mode::Automatic;
    assert(!p.advance(9300,true,true,false));
    assert(!p.advance(9400,false,false,false));
    assert(!p.advance(9500,false,true,true));
    p.invalidate_load();
    assert(p.overloaded());
    assert(!p.advance(9600,false,true,false));
    assert(p.phase()==450);
    puts("PASS: low power, motion off, desktop occlusion, cache and render-budget gates");
    const auto initial=motion_frame(0);
    assert(initial.far_x==0 && initial.near_x==0 && initial.river_x==0);
    const auto middle=motion_frame(25000);
    assert(middle.far_x>0 && middle.near_x<0 && middle.river_x>0);
    assert(breath(50000,50000)==65536);
    assert(breath(100000,50000)==0);
    puts("PASS: independent slow-motion phases");
    for(bool ink : {false,true}){
        unsigned changed=0;
        for(int y=0;y<900;y+=3){
            for(int x=0;x<1440;x+=3){
                const uint32_t a=scene_pixel(ink,x*256,y*256,initial);
                const uint32_t b=scene_pixel(ink,x*256,y*256,middle);
                assert(a<=0xffffffu && b<=0xffffffu);
                if(a!=b)++changed;
            }
        }
        assert(changed>100);
        std::printf("PASS: %s actual layer motion, %u sampled pixels changed\n",ink?"Ink Night":"Rice Paper",changed);
    }
    puts("PASS: wallpaper motion policy and scene rendering");
    return 0;
}
