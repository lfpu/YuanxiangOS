#ifndef YUANXIANGOS_WINDOW_CACHE_H
#define YUANXIANGOS_WINDOW_CACHE_H
#include <stdint.h>
#include "../vga.h"
#include "../memory/physical_memory.h"

namespace YuanxiangOS {
namespace Graphics {

// Bounded cache for opaque window clients during title-bar dragging.
// A single reusable physical allocation avoids per-frame allocations.
// Creation failure leaves the ordinary drawing path available.
class WindowCache {
    uint32_t* pixels_=nullptr;
    uint32_t pages_=0;
    uint32_t owner_=0;
    int width_=0,height_=0;
    bool valid_=false;
public:
    bool capture(uint32_t owner,int x,int y,int w,int h){
        valid_=false;
        if(!owner||w<=0||h<=0||w>VGA_MAX_WIDTH||h>VGA_MAX_HEIGHT)return false;
        constexpr uint32_t MaxBytes=4u*1024u*1024u;
        const uint32_t bytes=uint32_t(w)*uint32_t(h)*4u;
        if(bytes>MaxBytes)return false;
        const uint32_t pages=(bytes+Memory::PageSize-1)/Memory::PageSize;
        if(pages>pages_){
            release();
            if(!Memory::PhysicalMemory::ready()||Memory::PhysicalMemory::stats().free_pages<pages+2048u)return false;
            const uintptr_t address=Memory::PhysicalMemory::allocate(pages);
            if(!address)return false;
            pixels_=reinterpret_cast<uint32_t*>(address);
            pages_=pages;
        }
        if(!VGA::capture_rgb(x,y,w,h,pixels_))return false;
        owner_=owner;width_=w;height_=h;valid_=true;
        return true;
    }
    bool restore(uint32_t owner,int x,int y,int w,int h){
        if(!valid_||owner!=owner_||w!=width_||h!=height_)return false;
        VGA::blit_rgb(x,y,w,h,pixels_,width_);
        return true;
    }
    void invalidate(){valid_=false;owner_=0;}
    void release(){
        invalidate();
        if(pixels_)Memory::PhysicalMemory::release(reinterpret_cast<uintptr_t>(pixels_),pages_);
        pixels_=nullptr;pages_=0;width_=height_=0;
    }
};

}
}
#endif
