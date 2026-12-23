#include "virtio_gpu.h"
#include "virtio_gpu_protocol.h"
#include "virtio_pci.h"
#include "../memory/physical_memory.h"
#include "../process/process.h"
#include "../vga.h"

namespace GraphOS {
namespace Graphics {
namespace {
namespace P=VirtioProtocol;
using Memory::PhysicalMemory;
using Memory::PageSize;

struct Queue {
    uintptr_t memory;
    volatile P::Descriptor* descriptors;
    volatile P::AvailableRing* available;
    volatile P::UsedRing* used;
    uint16_t size,notify_offset,last_used;
};

static VirtioPCITransport transport={};
static PCIDevice device={};
static Queue control={},cursor={};
static uintptr_t command_page=0,backing_address=0;
static uint32_t backing_pages=0;
static int screen_width=0,screen_height=0;
static bool active=false,transport_enabled=false,dma_quarantined=false;
static uint32_t fence=0;

static void barrier(){
#if defined(__x86_64__)
    asm volatile("mfence" ::: "memory");
#else
    asm volatile("lock; addl $0, (%%esp)" ::: "memory", "cc");
#endif
}
static void clear_memory(uintptr_t address,uint32_t size){
    auto* p=reinterpret_cast<volatile uint8_t*>(address);
    for(uint32_t i=0;i<size;++i)p[i]=0;
}
static bool setup_queue(Queue& q,uint16_t index){
    auto* c=transport.common;
    c->queue_select=index;
    if(c->queue_enable)return false;
    uint16_t size=c->queue_size;
    if(size<2)return false;
    if(size>P::QueueCapacity)size=P::QueueCapacity;
    uint16_t power=1;
    while(power*2<=size)power*=2;
    size=power;
    q.memory=PhysicalMemory::allocate(3);
    if(!q.memory)return false;
    clear_memory(q.memory,3*PageSize);
    q.descriptors=reinterpret_cast<volatile P::Descriptor*>(q.memory);
    q.available=reinterpret_cast<volatile P::AvailableRing*>(q.memory+PageSize);
    q.used=reinterpret_cast<volatile P::UsedRing*>(q.memory+2*PageSize);
    q.size=size;q.last_used=0;
    q.available->flags=P::QueueNoInterrupt;
    c->queue_size=size;
    c->queue_msix_vector=0xffffu;
    c->queue_desc=q.memory;
    c->queue_driver=q.memory+PageSize;
    c->queue_device=q.memory+2*PageSize;
    q.notify_offset=c->queue_notify_off;
    const uint64_t displacement=uint64_t(q.notify_offset)*transport.notify_multiplier;
    if(displacement+2>transport.notify_length)return false;
    barrier();
    c->queue_enable=1;
    return c->queue_enable==1;
}

static P::ControlHeader header(uint32_t type){
    P::ControlHeader h={};
    h.type=type;
    h.flags=P::FlagFence;
    h.fence_id=++fence;
    return h;
}

static bool submit(const void* request,uint32_t request_size,void* response,uint32_t response_size,uint32_t expected){
    if(!command_page||!control.memory||!request||!response||request_size>1024||request_size<sizeof(P::ControlHeader)||response_size>2048||response_size<sizeof(P::ControlHeader))return false;
    auto* command=reinterpret_cast<volatile uint8_t*>(command_page);
    auto* reply=reinterpret_cast<volatile uint8_t*>(command_page+1024);
    const auto* source=static_cast<const uint8_t*>(request);
    for(uint32_t i=0;i<request_size;++i)command[i]=source[i];
    for(uint32_t i=0;i<response_size;++i)reply[i]=0;
    auto* desc=control.descriptors;
    desc[0].address=command_page;
    desc[0].length=request_size;
    desc[0].flags=P::DescriptorNext;
    desc[0].next=1;
    desc[1].address=command_page+1024;
    desc[1].length=response_size;
    desc[1].flags=P::DescriptorWrite;
    desc[1].next=0;
    const uint16_t index=control.available->index;
    control.available->ring[index%control.size]=0;
    barrier();
    control.available->index=uint16_t(index+1);
    barrier();
    if(!VirtioPCI::notify(transport,P::ControlQueue,control.notify_offset))return false;
    const uint32_t start=Process::Manager::ticks();
    bool completed=false;
    for(uint32_t spin=0;spin<20000000u;++spin){
        if(control.used->index!=control.last_used){completed=true;break;}
        if(Process::Manager::ticks()-start>=50u)break;
        asm volatile("pause":::"memory");
    }
    if(!completed)return false;
    barrier();
    if(uint16_t(control.used->index-control.last_used)!=1)return false;
    const uint16_t slot=control.last_used%control.size;
    const uint32_t id=control.used->ring[slot].id;
    const uint32_t length=control.used->ring[slot].length;
    ++control.last_used;
    if(transport.isr)(void)*transport.isr;
    if(id!=0||length!=response_size)return false;
    auto* destination=static_cast<uint8_t*>(response);
    for(uint32_t i=0;i<response_size;++i)destination[i]=reply[i];
    const auto* out=static_cast<const P::ControlHeader*>(response);
    const auto* in=static_cast<const P::ControlHeader*>(request);
    return out->type==expected&&(out->flags&P::FlagFence)&&out->fence_id==in->fence_id;
}

template<class T> static bool command(const T& request){
    P::ControlHeader response={};
    return submit(&request,sizeof(request),&response,sizeof(response),P::ResponseOK);
}

static bool transfer(int x,int y,int w,int h){
    P::Transfer2D request={};
    request.header=header(P::TransferToHost2D);
    request.rect={uint32_t(x),uint32_t(y),uint32_t(w),uint32_t(h)};
    request.offset=(uint64_t(y)*screen_width+x)*4u;
    request.resource_id=P::ResourceID;
    if(!command(request))return false;
    P::Flush flush={};
    flush.header=header(P::ResourceFlush);
    flush.rect=request.rect;
    flush.resource_id=P::ResourceID;
    return command(flush);
}

static void release_queue(Queue& q){
    if(q.memory)PhysicalMemory::release(q.memory,3);
    q={};
}

static bool fail(){VirtioGPU::shutdown();return false;}
}

bool VirtioGPU::ready(){return active;}

void VirtioGPU::shutdown(){
    active=false;
    if(dma_quarantined)return;
    if(transport_enabled){
        // Never recycle DMA buffers until the device acknowledges reset.
        const bool reset_ok=VirtioPCI::reset(transport);
        PCI::write16(device,4,uint16_t(transport.original_command&~4u));
        transport_enabled=false;
        if(!reset_ok){dma_quarantined=true;return;}
    }
    release_queue(control);release_queue(cursor);
    if(command_page)PhysicalMemory::release(command_page);
    if(backing_address)PhysicalMemory::release(backing_address,backing_pages);
    command_page=backing_address=0;backing_pages=0;
    screen_width=screen_height=0;
    transport={};
}

bool VirtioGPU::initialize(const PCIDevice& d,int width,int height){
    if(active)return true;
    if(dma_quarantined)return false;
    if(command_page||backing_address||control.memory||cursor.memory)return false;
    if(width<320||height<200||width>VGA_MAX_WIDTH||height>VGA_MAX_HEIGHT)return false;
    if(!PhysicalMemory::ready()||!VirtioPCI::discover(d,transport))return false;
    device=d;
    // Enable memory decoding and bus mastering, disable legacy INTx.
    PCI::write16(device,4,uint16_t(transport.original_command|0x406u));
    transport_enabled=true;
    if(!VirtioPCI::negotiate(transport))return fail();
    if(!setup_queue(control,P::ControlQueue)||!setup_queue(cursor,P::CursorQueue))return fail();
    command_page=PhysicalMemory::allocate();
    if(!command_page)return fail();
    clear_memory(command_page,PageSize);
    screen_width=width;screen_height=height;
    const uint32_t bytes=uint32_t(width)*height*4u;
    backing_pages=(bytes+PageSize-1u)/PageSize;
    if(PhysicalMemory::stats().free_pages<backing_pages+2048u)return fail();
    backing_address=PhysicalMemory::allocate(backing_pages);
    if(!backing_address)return fail();
    clear_memory(backing_address,backing_pages*PageSize);
    barrier();
    transport.common->device_status=15;
    if(transport.common->device_status!=15)return fail();
    P::ControlHeader query=header(P::GetDisplayInfo);
    P::DisplayInfoResponse info={};
    if(!submit(&query,sizeof(query),&info,sizeof(info),P::ResponseDisplayInfo))return fail();
    if(!info.modes[0].enabled)return fail();
    P::Create2D create={};
    create.header=header(P::ResourceCreate2D);
    create.resource_id=P::ResourceID;
    create.format=P::FormatB8G8R8X8;
    create.width=width;create.height=height;
    if(!command(create))return fail();
    P::AttachBacking attach={};
    attach.header=header(P::ResourceAttachBacking);
    attach.resource_id=P::ResourceID;attach.entry_count=1;
    attach.entry.address=backing_address;attach.entry.length=bytes;
    if(!command(attach))return fail();
    P::Scanout scanout={};
    scanout.header=header(P::SetScanout);
    scanout.rect={0,0,uint32_t(width),uint32_t(height)};
    scanout.scanout_id=0;scanout.resource_id=P::ResourceID;
    if(!command(scanout))return fail();
    if(!transfer(0,0,width,height))return fail();
    active=true;
    return true;
}

bool VirtioGPU::present(const uint32_t* pixels,int stride,int x,int y,int w,int h){
    if(!active||!pixels||stride<screen_width||x<0||y<0||w<=0||h<=0||x>=screen_width||y>=screen_height||w>screen_width-x||h>screen_height-y)return false;
    auto* backing=reinterpret_cast<uint32_t*>(backing_address);
    for(int py=y;py<y+h;++py){
        const uint32_t* src=pixels+py*stride+x;
        uint32_t* dst=backing+py*screen_width+x;
        uint32_t count=w;
        asm volatile("cld; rep movsl":"+S"(src),"+D"(dst),"+c"(count)::"memory","cc");
    }
    barrier();
    if(!transfer(x,y,w,h))return fail();
    return true;
}

}
}
