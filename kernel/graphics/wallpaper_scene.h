#ifndef YUANXIANGOS_WALLPAPER_SCENE_H
#define YUANXIANGOS_WALLPAPER_SCENE_H
#include "wallpaper_sampling.h"
#include "wallpaper_motion.h"
#include "wallpaper_layers.h"

namespace YuanxiangOS::Graphics::Wallpaper {

inline unsigned sample_alpha(const uint8_t* mask,int32_t x,int32_t y) {
    using namespace YuanxiangOS::BrandAssets;
    if(x<0 || y<0 || x>((LayerWidth-1)<<8) || y>((LayerHeight-1)<<8))return 0;
    const unsigned ix=unsigned(x)>>8, iy=unsigned(y)>>8;
    const unsigned fx=unsigned(x)&255u, fy=unsigned(y)&255u;
    const unsigned ix1=ix+1u<LayerWidth?ix+1u:ix;
    const unsigned iy1=iy+1u<LayerHeight?iy+1u:iy;
    const unsigned a=mask[iy*LayerWidth+ix];
    const unsigned b=mask[iy*LayerWidth+ix1];
    const unsigned c=mask[iy1*LayerWidth+ix];
    const unsigned d=mask[iy1*LayerWidth+ix1];
    // Flat mask interiors require no interpolation arithmetic.
    if(a==b && a==c && a==d)return a;
    const unsigned top=a*(256u-fx)+b*fx;
    const unsigned bottom=c*(256u-fx)+d*fx;
    return (top*(256u-fy)+bottom*fy+32768u)>>16;
}

inline uint32_t layer(uint32_t background,uint32_t color,const uint8_t* mask,int32_t x,int32_t y,unsigned opacity) {
    const unsigned coverage=sample_alpha(mask,x,y);
    if(!coverage)return background;
    return mix_rgb(background,color,(coverage*opacity+127u)/255u);
}

// Original 1440x900 scene coordinates mapped into padded masks.
// The four masks are shared by both themes; no runtime texture allocation.
inline uint32_t scene_pixel(bool ink,int32_t x,int32_t y,const MotionFrame& frame) {
    using namespace YuanxiangOS::BrandAssets;
    x+=LayerPadX*256;
    y+=LayerPadY*256;
    const uint32_t mountain=ink?0x718c78u:0x9ead9bu;
    const uint32_t mist=ink?0x83978au:0x8ea391u;
    const uint32_t bamboo=ink?0x98b09eu:0x476b58u;
    uint32_t rgb=ink?0x171e1bu:0xefe9dcu;
    // Empty sky needs no mask sampling. Foreground bamboo stays stationary.
    if(y<380*256)return rgb;
    rgb=layer(rgb,mountain,FarMountainMask,x-frame.far_x,y-frame.far_y,33);
    if(y>=500*256)rgb=layer(rgb,mountain,NearMountainMask,x-frame.near_x,y-frame.near_y,44);
    if(y>=700*256 && y<900*256)rgb=layer(rgb,mist,RiverMask,x-frame.river_x,y-frame.river_y,67);
    if(x>=1240*256 && y>=425*256 && y<780*256)rgb=layer(rgb,bamboo,BambooMask,x,y,59);
    return rgb;
}

}
#endif
