#include "../../kernel/graphics/wallpaper_sampling.h"
#include <cassert>
#include <cstdio>
using namespace YuanxiangOS::Graphics::Wallpaper;
int main() {
    const uint32_t image[4]={0x000000,0xff0000,0x00ff00,0xffffff};
    assert(sample(image,2,2,0,0)==0);
    assert(sample(image,2,2,128,0)==0x800000);
    assert(sample(image,2,2,0,128)==0x008000);
    assert(sample(image,2,2,128,128)==0x808040);
    assert(sample(image,2,2,256,256)==0xffffff);
    assert(sample(image,2,2,UINT32_MAX,UINT32_MAX)==0xffffff);
    assert(sample(image,1,1,100,100)==0);
    assert(sample(nullptr,0,0,0,0)==0);
    puts("PASS: bilinear interpolation and bounded edge sampling");
    const unsigned widths[]={800,1024,1280,1440,1920};
    const unsigned heights[]={600,768,720,900,1080};
    for(unsigned i=0;i<5;++i) {
        const auto m=cover(1440,900,widths[i],heights[i]);
        assert(m.step>0);
        assert(uint64_t(m.offset_x)+uint64_t(m.step)*widths[i]<=(1440ULL<<16));
        assert(uint64_t(m.offset_y)+uint64_t(m.step)*heights[i]<=(900ULL<<16));
        assert(m.offset_x==0 || m.offset_y==0 || m.offset_x<widths[i] || m.offset_y<heights[i]);
    }
    assert(cover(1440,900,1440,900).step==65536u);
    assert(cover(1440,900,0,0).step==0);
    puts("PASS: aspect-preserving cover across five resolutions");
    return 0;
}
