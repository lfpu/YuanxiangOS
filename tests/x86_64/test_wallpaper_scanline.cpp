#include "../../kernel/graphics/wallpaper_scanline.h"
#include <cassert>
#include <cstdio>
using namespace YuanxiangOS::Graphics::Wallpaper;
using namespace YuanxiangOS::BrandAssets;

static void verify(const uint8_t* mask){
    RidgeBounds bounds;
    bounds.initialize(mask);
    unsigned count=0;
    for(int y=0;y<LayerHeight*256;y+=173){
        for(int x=0;x<LayerWidth*256;x+=197){
            assert(ridge_alpha(mask,bounds,x,y)==sample_alpha(mask,x,y));
            ++count;
        }
    }
    assert(ridge_alpha(mask,bounds,-1,0)==0);
    assert(ridge_alpha(mask,bounds,0,-1)==0);
    assert(ridge_alpha(mask,bounds,LayerWidth*256,0)==0);
    std::printf("PASS: %u exact alpha sampling comparisons\n",count);
}

int main(){
    verify(FarMountainMask);
    verify(NearMountainMask);
    puts("PASS: ridge bounds preserve original antialiasing");
    static SceneColumns scene;
    static uint32_t row[1920];
    const unsigned widths[]={800,1280,1920};
    const unsigned heights[]={600,720,1080};
    unsigned long long comparisons=0;
    for(unsigned r=0;r<3;++r){
        const auto map=cover(1440,900,widths[r],heights[r]);
        for(unsigned phase=0;phase<=50000;phase+=12500){
            const auto frame=motion_frame(phase);
            scene.prepare(widths[r],map,frame);
            for(unsigned theme=0;theme<2;++theme){
                for(unsigned y=0;y<heights[r];y+=3){
                    const int32_t sy=int32_t((map.offset_y+y*map.step)>>8);
                    render_scanline(row,0,widths[r],sy,theme!=0,scene,frame);
                    for(unsigned x=0;x<widths[r];++x){
                        const int32_t sx=int32_t((map.offset_x+x*map.step)>>8);
                        assert(row[x]==scene_pixel(theme!=0,sx,sy,frame));
                        ++comparisons;
                    }
                    render_scanline(row,17,113,sy,theme!=0,scene,frame);
                    for(unsigned x=0;x<113;++x){
                        const int32_t sx=int32_t((map.offset_x+(x+17)*map.step)>>8);
                        assert(row[x]==scene_pixel(theme!=0,sx,sy,frame));
                    }
                }
            }
        }
    }
    std::printf("PASS: %llu exact optimized scene pixel comparisons\n",comparisons);
    puts("PASS: full and clipped scanline rendering in both themes at three resolutions");
    return 0;
}
