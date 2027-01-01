#ifndef YUANXIANGOS_WALLPAPER_FRAME_CACHE_H
#define YUANXIANGOS_WALLPAPER_FRAME_CACHE_H
#include "wallpaper_scanline.h"
#include "../memory/physical_memory.h"

namespace YuanxiangOS::Graphics::Wallpaper {

// Optional double-buffered decoration cache. All generation is cooperative
// in the existing GUI context, with bounded work per update.
class FrameCache {
    uint32_t* front_=nullptr;
    uint32_t* back_=nullptr;
    uint32_t pages_=0;
    unsigned width_=0,height_=0,next_row_=0;
    bool ready_=false,building_=false;
    bool ink_=false;
    Mapping mapping_{};
    MotionFrame frame_{};
    SceneColumns scene_{};
public:
    bool ready() const { return ready_; }
    bool building() const { return building_; }
    const uint32_t* pixels() const { return ready_?front_:nullptr; }
    unsigned width() const { return width_; }
    void cancel(){ building_=false; next_row_=0; }
    void invalidate(){ cancel(); ready_=false; }
    bool allocate(unsigned width,unsigned height){
        using namespace YuanxiangOS::Memory;
        if(!width||!height||width>1920||height>1080)return false;
        if(front_&&back_)return width==width_&&height==height_;
        if(!PhysicalMemory::ready())return false;
        const uint32_t pages=(width*height*sizeof(uint32_t)+PageSize-1)/PageSize;
        // Keep 32 MiB available for applications and server workloads.
        if(PhysicalMemory::stats().free_pages<pages*2u+8192u)return false;
        const uintptr_t a=PhysicalMemory::allocate(pages);
        if(!a)return false;
        const uintptr_t b=PhysicalMemory::allocate(pages);
        if(!b){PhysicalMemory::release(a,pages);return false;}
        front_=reinterpret_cast<uint32_t*>(a);
        back_=reinterpret_cast<uint32_t*>(b);
        width_=width; height_=height; pages_=pages;
        return true;
    }
    void release(){
        using namespace YuanxiangOS::Memory;
        invalidate();
        if(front_)PhysicalMemory::release(reinterpret_cast<uintptr_t>(front_),pages_);
        if(back_)PhysicalMemory::release(reinterpret_cast<uintptr_t>(back_),pages_);
        front_=back_=nullptr;
        width_=height_=pages_=0;
    }
    bool begin(bool ink,unsigned width,unsigned height,const MotionFrame& frame){
        if(building_||!allocate(width,height))return false;
        ink_=ink; frame_=frame;
        mapping_=cover(1440,900,width,height);
        scene_.prepare(width,mapping_,frame_);
        next_row_=0; building_=true;
        return true;
    }
    // Publish only after all rows are complete; never expose partial frames.
    bool step(unsigned rows=24){
        if(!building_||!rows)return false;
        while(rows--&&next_row_<height_){
            const int32_t sy=int32_t((mapping_.offset_y+next_row_*mapping_.step)>>8);
            render_scanline(back_+next_row_*width_,0,width_,sy,ink_,scene_,frame_);
            ++next_row_;
        }
        if(next_row_!=height_)return false;
        auto* previous=front_; front_=back_; back_=previous;
        ready_=true; building_=false;
        return true;
    }
};

}
#endif
