#include "vbe_flip.h"
#include "../memory/virtual_memory.h"
#include "../vga.h"
#include "frame_damage.h"
#include "../memory/physical_memory.h"

namespace GraphOS {
namespace Graphics {
namespace {
constexpr uint16_t IndexPort=0x1ce,DataPort=0x1cf;
constexpr uint16_t RegID=0,RegX=1,RegY=2,RegBPP=3,RegEnable=4,RegVirtualWidth=6,RegVirtualHeight=7,RegXOffset=8,RegYOffset=9,RegMemory64K=10;
uintptr_t base=0;
int screenW=0,screenH=0,pitchBytes=0;
int front=0;
bool active=false;
uint32_t stage=0;
uint32_t copied=0;
uint32_t* pageShadow=nullptr;
uint32_t allocatedShadowPages=0;
bool shadowValid[2]={false,false};
// A low-memory alternative: exact, lossless per-row run-length encoding
// is evaluated separately. Do not use lossy hashes to skip pixel writes.
struct Damage {int x,y,w,h;};
Damage previous={};
// Track valid scanout pages so the first presentation does not duplicate
// a full-screen repair that is already covered by current damage.
uint32_t flipCount=0;

void write16(uint16_t port,uint16_t value){asm volatile("outw %0,%1"::"a"(value),"Nd"(port):"memory");}
uint16_t read16(uint16_t port){uint16_t value;asm volatile("inw %1,%0":"=a"(value):"Nd"(port):"memory");return value;}
uint16_t reg(uint16_t index){write16(IndexPort,index);return read16(DataPort);}
void setreg(uint16_t index,uint16_t value){write16(IndexPort,index);write16(DataPort,value);}

bool mapped(uintptr_t address,uint32_t size){
    if(address<Memory::UserAddressEnd||!size||uint64_t(address)+size>0x100000000ull)return false;
    const auto root=Memory::VirtualMemory::kernel_directory();
    const uint32_t first=address>>12,last=(uint64_t(address)+size-1)>>12;
    for(uint32_t page=first;;++page){
        const uintptr_t p=page<<12;
        const auto q=Memory::VirtualMemory::translate(root,p);
        if(!q.present||q.user||!q.writable||q.physical!=p)return false;
        if(page==last)break;
    }
    return true;
}

int minv(int a,int b){return a<b?a:b;}
int maxv(int a,int b){return a>b?a:b;}

void copy_damage(int page,const uint32_t* pixels,int stride,Damage d){
    if(d.w<=0||d.h<=0)return;
    // Actual writes are counted below, after unchanged blocks are removed.
    for(int y=d.y;y<d.y+d.h;++y){
        const uint32_t* src=pixels+y*stride+d.x;
        volatile uint32_t* dst=reinterpret_cast<volatile uint32_t*>(base+uint32_t(page*screenH+y)*pitchBytes+uint32_t(d.x)*4u);
        uint32_t* shadow=pageShadow?pageShadow+uint32_t(page*screenH+y)*screenW+d.x:nullptr;
        if(!shadow||!shadowValid[page]){
            uint32_t count=d.w;
            copied+=count;
            if(shadow)for(int k=0;k<d.w;++k)shadow[k]=src[k];
            asm volatile("cld; rep movsl":"+S"(src),"+D"(dst),"+c"(count)::"memory","cc");
            continue;
        }
        int pos=0;
        while(pos<d.w){
            int block=minv(FrameDamage::BlockPixels,d.w-pos);
            if(!FrameDamage::changed(src+pos,shadow+pos,block)){pos+=block;continue;}
            int first=pos;
            pos+=block;
            while(pos<d.w){
                block=minv(FrameDamage::BlockPixels,d.w-pos);
                if(!FrameDamage::changed(src+pos,shadow+pos,block))break;
                pos+=block;
            }
            uint32_t count=pos-first;
            copied+=count;
            for(int k=first;k<pos;++k)shadow[k]=src[k];
            const uint32_t* s=src+first;
            volatile uint32_t* d=dst+first;
            asm volatile("cld; rep movsl":"+S"(s),"+D"(d),"+c"(count)::"memory","cc");
        }
    }
}
}

bool VBEFlip::ready(){return active;}
uint32_t VBEFlip::diagnostic_stage(){return stage;}
uint16_t VBEFlip::diagnostic_register(uint16_t index){return index<=10?reg(index):0xffffu;}

bool VBEFlip::initialize(const PCIDevice& dev,uintptr_t framebuffer,int width,int height,int pitch){
    // Enable initially only for VirtualBox VBoxVGA. Keep QEMU software baseline unchanged.
    stage=1;
    if(dev.vendor!=0x80ee||dev.device!=0xbeef)return false;
    stage=2;
    if(width<=0||height<=0||width>VGA_MAX_WIDTH||height>VGA_MAX_HEIGHT||pitch!=width*4)return false;
    bool matchingBar=false;
    for(unsigned i=0;i<6;++i){
        const uint32_t bar=PCI::read32(dev,0x10+i*4);
        if(bar&&bar!=0xffffffffu&&!(bar&1u)&&(bar&0xfffffff0u)==framebuffer)matchingBar=true;
    }
    stage=3;
    if(!matchingBar)return false;
    stage=4;
    const uint16_t id=reg(RegID);
    if(id<0xb0c2u||id>0xb0c5u)return false;
    stage=5;
    if((reg(RegEnable)&0x41u)!=0x41u||reg(RegX)!=width||reg(RegY)!=height||reg(RegBPP)!=32)return false;
    stage=6;
    if(reg(RegVirtualWidth)!=width||reg(RegXOffset)!=0||reg(RegYOffset)!=0)return false;
    stage=7;
    const uint32_t bytes=uint32_t(pitch)*height*2u;
    // VBoxVGA 0xB0C4 exposes a different extension at register 10.
    // Derive usable display capacity from the device-reported virtual height.
    // Require two complete scanout pages and a matching PCI framebuffer BAR.
    const uint32_t virtualHeight=reg(RegVirtualHeight);
    if(virtualHeight<static_cast<uint32_t>(height)*2u)return false;
    const uint64_t available=uint64_t(virtualHeight)*uint32_t(pitch);
    if(available<bytes||uint64_t(framebuffer)+available>0x100000000ull)return false;
    stage=8;
    if(!mapped(framebuffer,bytes))return false;
    stage=9;
    base=framebuffer;screenW=width;screenH=height;pitchBytes=pitch;
    front=0;previous={0,0,width,height};
    // REP MOVSL is the validated production transfer path.
    // Optional RAM shadow: never consume the memory reserve required by apps.
    const uint32_t shadowPages=(bytes+Memory::PageSize-1)/Memory::PageSize;
    if(Memory::PhysicalMemory::stats().free_pages>=shadowPages+4096u){
        pageShadow=reinterpret_cast<uint32_t*>(Memory::PhysicalMemory::allocate(shadowPages));
        if(pageShadow)allocatedShadowPages=shadowPages;
    }
    shadowValid[0]=shadowValid[1]=false;
    active=true;
    return true;
}

bool VBEFlip::present(const uint32_t* pixels,int stride,int x,int y,int w,int h){
    if(!active||!pixels||stride<screenW||x<0||y<0||w<=0||h<=0||x>=screenW||y>=screenH||w>screenW-x||h>screenH-y)return false;
    const Damage current={x,y,w,h};
    const int next=1-front;
    // Establish a complete RAM/VRAM image before enabling differential
    // writes for either scanout page, even if the first request is partial.
    if(pageShadow&&!shadowValid[next]){
        copy_damage(next,pixels,stride,{0,0,screenW,screenH});
        shadowValid[next]=true;
    }
    // The hidden page is one frame behind. Repair its preceding damage
    // as well as the current damage using the final composed RGB surface.
    // Copy the current damage once. Repair only the non-overlapping
    // portions of the preceding frame's damage on the hidden page.
    const int ix1=maxv(previous.x,current.x);
    const int iy1=maxv(previous.y,current.y);
    const int ix2=minv(previous.x+previous.w,current.x+current.w);
    const int iy2=minv(previous.y+previous.h,current.y+current.h);
    if(ix1>=ix2||iy1>=iy2){
        copy_damage(next,pixels,stride,previous);
    }else{
        copy_damage(next,pixels,stride,{previous.x,previous.y,previous.w,iy1-previous.y});
        copy_damage(next,pixels,stride,{previous.x,iy2,previous.w,previous.y+previous.h-iy2});
        copy_damage(next,pixels,stride,{previous.x,iy1,ix1-previous.x,iy2-iy1});
        copy_damage(next,pixels,stride,{ix2,iy1,previous.x+previous.w-ix2,iy2-iy1});
    }
    copy_damage(next,pixels,stride,current);
    if(pageShadow)shadowValid[next]=true;
    asm volatile("":::"memory");
    setreg(RegYOffset,static_cast<uint16_t>(next*screenH));
    if(reg(RegYOffset)!=next*screenH){
        // Restore the original visible page before returning to software.
        copy_damage(0,pixels,stride,{0,0,screenW,screenH});
        asm volatile("":::"memory");
        setreg(RegYOffset,0);
        active=false;
        if(pageShadow){
            Memory::PhysicalMemory::release(reinterpret_cast<uintptr_t>(pageShadow),allocatedShadowPages);
            pageShadow=nullptr;allocatedShadowPages=0;
        }
        return false;
    }
    front=next;previous=current;++flipCount;
    return true;
}

}
}

namespace GraphOS {
namespace Graphics {
uint32_t VBEFlip::copied_pixels(){return copied;}
uint32_t VBEFlip::shadow_bytes(){return allocatedShadowPages*Memory::PageSize;}
void VBEFlip::reset_copy_stats(){copied=0;}
}
}
