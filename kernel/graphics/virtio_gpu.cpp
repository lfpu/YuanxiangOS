#include "virtio_gpu.h"
#include "virtio_gpu_protocol.h"
#include "virtio_pci.h"
#include "../drivers/virtio/split_queue.h"
#include "../drivers/virtio/lifecycle_probe.h"
#include "../memory/physical_memory.h"
#include "../platform/clock.h"
#include "../platform/monotonic_deadline.h"
#include "../vga.h"
#include "../port.h"

namespace YuanxiangOS {
namespace Graphics {
namespace {
namespace P=VirtioProtocol;
using Memory::PhysicalMemory;
using Memory::PageSize;

using Virtio::SplitQueue;
using Platform::DmaBuffer;

static VirtioPCITransport transport={};
static PCIDevice device={};
static SplitQueue control,cursor;
static DmaBuffer command_buffer,backing_buffer;
static uintptr_t command_page=0,backing_address=0;
static int screen_width=0,screen_height=0;
static bool active=false,transport_enabled=false,dma_quarantined=false;
static unsigned initialization_stage=0;
static bool runtime_failed=false;
static void report_initialization_failure(){
    const char* message="[VIRTIO-GPU] Initialization failed stage=";
    while(*message){unsigned spin=0;while(!(inb(0x3fd)&0x20u)&&spin<10000u)++spin;if(spin==10000u)return;outb(0x3f8,static_cast<uint8_t>(*message++));}
    const char digits[]="0123456789abcdef";
    const char suffix[]={digits[(initialization_stage>>4)&15u],digits[initialization_stage&15u],'\r','\n',0};
    message=suffix;
    while(*message){unsigned spin=0;while(!(inb(0x3fd)&0x20u)&&spin<10000u)++spin;if(spin==10000u)return;outb(0x3f8,static_cast<uint8_t>(*message++));}
}
static uint32_t fence=0;

static void barrier(){DmaBuffer::barrier();}

static P::ControlHeader header(uint32_t type){
    P::ControlHeader h={};
    h.type=type;
    h.flags=P::FlagFence;
    h.fence_id=++fence;
    return h;
}

static bool submit(const void* request,uint32_t request_size,void* response,uint32_t response_size,uint32_t expected){
    if(!command_page||!control.ready()||control.pending()||!request||!response||
       request_size>1024||request_size<sizeof(P::ControlHeader)||
       response_size>2048||response_size<sizeof(P::ControlHeader))return false;
    auto* command=reinterpret_cast<volatile uint8_t*>(command_page);
    auto* reply=reinterpret_cast<volatile uint8_t*>(command_page+1024);
    const auto* source=static_cast<const uint8_t*>(request);
    for(uint32_t i=0;i<request_size;++i)command[i]=source[i];
    for(uint32_t i=0;i<response_size;++i)reply[i]=0;
    if(!control.descriptor(0,command_buffer,0,request_size,false,true,1)||
       !control.descriptor(1,command_buffer,1024,response_size,true,false))return false;
    if(!control.submit(transport,0))return false;
    const Platform::MonotonicDeadline deadline(500);
    bool completed=false;
    uint32_t length=0;
    for(uint32_t spin=0;spin<20000000u;++spin){
        const auto result=control.poll(transport,length);
        if(result==SplitQueue::Completion::Invalid)return false;
        if(result==SplitQueue::Completion::Complete){completed=true;break;}
        if(deadline.expired())break;
        asm volatile("pause":::"memory");
    }
    if(!completed||length!=response_size)return false;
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

// Queue storage and reclamation are owned by Virtio::SplitQueue.

static bool fail(){report_initialization_failure();VirtioGPU::shutdown();return false;}
}

bool VirtioGPU::ready(){return active;}

#if defined(YUANXIANGOS_VIRTIO_LIFECYCLE_FIXTURE)
bool VirtioGPU::lifecycle_test(const PCIDevice& d,int width,int height) {
    namespace Probe = YuanxiangOS::Virtio::LifecycleProbe;
#if defined(YUANXIANGOS_VIRTIO_LIFECYCLE_FAULT_FIXTURE)
    const auto original_command = command_buffer.cpu_address();
    const auto original_backing = backing_buffer.cpu_address();
    const bool isolated = Probe::quarantine(Platform::DriverKind::VirtioGpu,
        [] { VirtioGPU::shutdown(); },
        [&] { return VirtioGPU::initialize(d,width,height); },
        [] { return VirtioGPU::ready(); },
        [&] {
            uint32_t pixel = 0;
            return dma_quarantined && control.allocated() && cursor.allocated() &&
                   !control.ready() && !cursor.ready() &&
                   command_buffer.quarantined() && backing_buffer.quarantined() &&
                   command_buffer.cpu_address() == original_command &&
                   backing_buffer.cpu_address() == original_backing &&
                   !VirtioGPU::present(&pixel,width,0,0,1,1);
        });
    Probe::log(isolated ? "[VIRTIO-LIFECYCLE-FAULT] GPU QUARANTINE PASS\r\n" : "[VIRTIO-LIFECYCLE-FAULT] GPU FAIL\r\n");
    // Never publish a quarantined device as an accelerated backend.
    return false;
#else
    const bool passed = Probe::cycles(Platform::DriverKind::VirtioGpu,
        [] { VirtioGPU::shutdown(); },
        [&] { return VirtioGPU::initialize(d,width,height); },
        [] { return VirtioGPU::ready(); },
        [&] {
            return screen_width == width && screen_height == height &&
                   command_buffer.published() && backing_buffer.published() &&
                   control.ready() && cursor.ready() && !control.pending() &&
                   transfer(0,0,width,height);
        });
    Probe::log(passed ? "[VIRTIO-LIFECYCLE] GPU THREE CYCLES PASS\r\n" : "[VIRTIO-LIFECYCLE] GPU FAIL\r\n");
    return passed;
#endif
}
#endif

void VirtioGPU::shutdown(){
    active=false;
    if(dma_quarantined)return;
    bool confirmed=true;
    if(transport_enabled){
        // Never recycle DMA buffers until reset is acknowledged and PCI
        // bus mastering has been disabled successfully.
        const bool reset_ok=VirtioPCI::reset(transport);
        PCI::write16(device,4,uint16_t(transport.original_command&~4u));
        confirmed=reset_ok&&!(PCI::read16(device,4)&4u);
#if defined(YUANXIANGOS_VIRTIO_LIFECYCLE_FAULT_FIXTURE)
        if(confirmed&&!runtime_failed&&initialization_stage==11){
            confirmed=false;
            YuanxiangOS::Virtio::LifecycleProbe::log("[VIRTIO-LIFECYCLE-FAULT] GPU RESET CONFIRMATION WITHHELD\r\n");
        }
#endif
        transport_enabled=false;
    }
    if(!confirmed){
        control.release_after_reset(false);
        cursor.release_after_reset(false);
        command_buffer.quarantine();
        backing_buffer.quarantine();
        dma_quarantined=true;
        VirtioPCI::release_binding(transport,false,true);
        return;
    }
    const bool control_ok=control.release_after_reset(true);
    const bool cursor_ok=cursor.release_after_reset(true);
    const bool command_ok=command_buffer.release_after_quiesce(true);
    const bool backing_ok=backing_buffer.release_after_quiesce(true);
    if(!control_ok||!cursor_ok||!command_ok||!backing_ok){
        dma_quarantined=true;
        VirtioPCI::release_binding(transport,false,true);
        return;
    }
    VirtioPCI::release_binding(transport,true,runtime_failed||initialization_stage!=11);
    command_page=backing_address=0;
    screen_width=screen_height=0;
    transport={};
}

bool VirtioGPU::initialize(const PCIDevice& d,int width,int height){
    if(active)return true;
    if(dma_quarantined)return false;
    if(command_buffer.ready()||backing_buffer.ready()||control.allocated()||cursor.allocated())return false;
    if(width<320||height<200||width>VGA_MAX_WIDTH||height>VGA_MAX_HEIGHT)return false;
    runtime_failed=false;
    initialization_stage=1;
    if(!PhysicalMemory::ready()||!VirtioPCI::discover(d,transport,0x1050)){report_initialization_failure();return false;}
    device=d;
    // Enable memory decoding, disable INTx, keep bus mastering disabled
    // until every DMA buffer and queue has been prepared.
    PCI::write16(device,4,uint16_t((transport.original_command|0x402u)&~4u));
    transport_enabled=true;
    initialization_stage=2;
    if(!VirtioPCI::negotiate(transport,2,0))return fail();
    initialization_stage=3;
    if(!control.configure(transport,P::ControlQueue,2)||!cursor.configure(transport,P::CursorQueue,2))return fail();
    initialization_stage=4;
    if(!command_buffer.allocate(PageSize))return fail();
    command_page=command_buffer.cpu_address();
    screen_width=width;screen_height=height;
    const uint32_t bytes=uint32_t(width)*height*4u;
    const uint32_t backing_pages=(bytes+PageSize-1u)/PageSize;
    if(PhysicalMemory::stats().free_pages<backing_pages+2048u)return fail();
    if(!backing_buffer.allocate(bytes))return fail();
    backing_address=backing_buffer.cpu_address();
    if(!command_buffer.publish()||!backing_buffer.publish())return fail();
    barrier();
    PCI::write16(device,4,uint16_t(transport.original_command|0x406u));
    if((PCI::read16(device,4)&0x406u)!=0x406u)return fail();
    initialization_stage=5;
    transport.common->device_status=15;
    if(transport.common->device_status!=15)return fail();
    initialization_stage=6;
    P::ControlHeader query=header(P::GetDisplayInfo);
    P::DisplayInfoResponse info={};
    if(!submit(&query,sizeof(query),&info,sizeof(info),P::ResponseDisplayInfo))return fail();
    if(!info.modes[0].enabled)return fail();
    initialization_stage=7;
    P::Create2D create={};
    create.header=header(P::ResourceCreate2D);
    create.resource_id=P::ResourceID;
    create.format=P::FormatB8G8R8X8;
    create.width=width;create.height=height;
    if(!command(create))return fail();
    initialization_stage=8;
    P::AttachBacking attach={};
    attach.header=header(P::ResourceAttachBacking);
    attach.resource_id=P::ResourceID;attach.entry_count=1;
    attach.entry.address=backing_buffer.device_address();attach.entry.length=bytes;
    if(!command(attach))return fail();
    initialization_stage=9;
    P::Scanout scanout={};
    scanout.header=header(P::SetScanout);
    scanout.rect={0,0,uint32_t(width),uint32_t(height)};
    scanout.scanout_id=0;scanout.resource_id=P::ResourceID;
    if(!command(scanout))return fail();
    initialization_stage=10;
    if(!transfer(0,0,width,height))return fail();
    if(!VirtioPCI::activate_binding(transport))return fail();
    initialization_stage=11;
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
    if(!transfer(x,y,w,h)){
        runtime_failed=true;
        VirtioGPU::shutdown();
        return false;
    }
    return true;
}

}
}
