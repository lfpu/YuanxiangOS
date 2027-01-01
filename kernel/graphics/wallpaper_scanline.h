#ifndef YUANXIANGOS_WALLPAPER_SCANLINE_H
#define YUANXIANGOS_WALLPAPER_SCANLINE_H
#include "wallpaper_scene.h"

namespace YuanxiangOS::Graphics::Wallpaper {

// Each mountain mask describes a continuous filled region beneath a ridge.
// Precompute conservative vertical bounds for every source column.
struct RidgeBounds {
    uint16_t first[YuanxiangOS::BrandAssets::LayerWidth]{};
    uint16_t solid[YuanxiangOS::BrandAssets::LayerWidth]{};
    void initialize(const uint8_t* mask) {
        using namespace YuanxiangOS::BrandAssets;
        for(int x=0;x<LayerWidth;++x){
            int first_y=LayerHeight;
            int solid_y=LayerHeight;
            // Find the exact first nonzero coverage and the contiguous
            // fully opaque suffix. Preserve all antialiasing lobes.
            for(int y=0;y<LayerHeight;++y){
                if(mask[y*LayerWidth+x]){first_y=y;break;}
            }
            for(int y=LayerHeight-1;y>=0;--y){
                if(mask[y*LayerWidth+x]!=255u)break;
                solid_y=y;
            }
            first[x]=uint16_t(first_y);
            solid[x]=uint16_t(solid_y);
        }
    }
};

inline unsigned ridge_alpha(const uint8_t* mask,const RidgeBounds& bounds,int32_t x,int32_t y){
    using namespace YuanxiangOS::BrandAssets;
    if(x<0||y<0||x>((LayerWidth-1)<<8)||y>((LayerHeight-1)<<8))return 0;
    const unsigned ix=unsigned(x)>>8;
    const unsigned next=ix+1u<LayerWidth?ix+1u:ix;
    const unsigned first=bounds.first[ix]<bounds.first[next]?bounds.first[ix]:bounds.first[next];
    const unsigned solid=bounds.solid[ix]>bounds.solid[next]?bounds.solid[ix]:bounds.solid[next];
    const unsigned iy=unsigned(y)>>8;
    if(iy+1u<first)return 0;
    if(iy>=solid)return 255;
    return sample_alpha(mask,x,y);
}

// Precompute source-column coverage bounds once per animation frame.
// Flat mountain interiors use constant colors; only ridge edges require sampling.
struct SceneColumns {
    struct Column {
        int32_t x, far_x, near_x, river_x;
        int32_t far_first, far_solid, near_first, near_solid;
    };
    Column columns[1920]{};
    RidgeBounds far_bounds, near_bounds;
    bool initialized=false;
    void prepare(unsigned width,const Mapping& mapping,const MotionFrame& frame){
        using namespace YuanxiangOS::BrandAssets;
        if(!initialized){
            far_bounds.initialize(FarMountainMask);
            near_bounds.initialize(NearMountainMask);
            initialized=true;
        }
        for(unsigned i=0;i<width && i<1920;++i){
            auto& c=columns[i];
            c.x=int32_t((mapping.offset_x+i*mapping.step)>>8)+LayerPadX*256;
            c.far_x=c.x-frame.far_x;
            c.near_x=c.x-frame.near_x;
            c.river_x=c.x-frame.river_x;
            limits(far_bounds,c.far_x,frame.far_y,c.far_first,c.far_solid);
            limits(near_bounds,c.near_x,frame.near_y,c.near_first,c.near_solid);
        }
    }
    static void limits(const RidgeBounds& bounds,int32_t x,int32_t dy,int32_t& first,int32_t& solid){
        using namespace YuanxiangOS::BrandAssets;
        if(x<0 || x>((LayerWidth-1)<<8)){first=solid=0x7fffffff;return;}
        const unsigned ix=unsigned(x)>>8;
        const unsigned next=ix+1u<LayerWidth?ix+1u:ix;
        first=(int32_t(bounds.first[ix]<bounds.first[next]?bounds.first[ix]:bounds.first[next])-1)*256+dy;
        solid=int32_t(bounds.solid[ix]>bounds.solid[next]?bounds.solid[ix]:bounds.solid[next])*256+dy;
    }
};

inline void render_scanline(uint32_t* output,unsigned start,unsigned count,int32_t y,bool ink,const SceneColumns& scene,const MotionFrame& frame){
    using namespace YuanxiangOS::BrandAssets;
    y+=LayerPadY*256;
    const uint32_t background=ink?0x171e1bu:0xefe9dcu;
    const uint32_t mountain=ink?0x718c78u:0x9ead9bu;
    const uint32_t mist=ink?0x83978au:0x8ea391u;
    const uint32_t bamboo=ink?0x98b09eu:0x476b58u;
    const uint32_t far_color=mix_rgb(background,mountain,33);
    const uint32_t near_color=mix_rgb(background,mountain,44);
    const uint32_t combined=mix_rgb(far_color,mountain,44);
    const bool river_row=y>=700*256 && y<900*256;
    const bool bamboo_row=y>=425*256 && y<780*256;
    for(unsigned i=0;i<count;++i){
        const auto& c=scene.columns[start+i];
        uint32_t rgb=background;
        if(y>=380*256){
            const bool far_full=y>=c.far_solid;
            const bool near_full=y>=500*256 && y>=c.near_solid;
            if(far_full && near_full)rgb=combined;
            else{
                if(far_full)rgb=far_color;
                else if(y>=c.far_first)rgb=layer(rgb,mountain,FarMountainMask,c.far_x,y-frame.far_y,33);
                if(near_full)rgb=rgb==background?near_color:mix_rgb(rgb,mountain,44);
                else if(y>=500*256 && y>=c.near_first)rgb=layer(rgb,mountain,NearMountainMask,c.near_x,y-frame.near_y,44);
            }
            if(river_row)rgb=layer(rgb,mist,RiverMask,c.river_x,y-frame.river_y,67);
            if(bamboo_row && c.x>=1240*256)rgb=layer(rgb,bamboo,BambooMask,c.x,y,59);
        }
        output[i]=rgb;
    }
}

inline uint32_t ridge_pixel(uint32_t background,uint32_t full,unsigned alpha){
    if(!alpha)return background;
    if(alpha==255)return full;
    return mix_rgb(background,full,(alpha*256u+127u)/255u);
}

}
#endif
