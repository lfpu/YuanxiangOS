#include "virtio_pci.h"
#include "../memory/virtual_memory.h"

namespace GraphOS {
namespace Graphics {
namespace {

bool map_capability(const PCIDevice& d,uint8_t cap,uintptr_t& address,uint32_t& length){
    const uint8_t bar=PCI::read8(d,cap+4);
    if(bar>=6)return false;
    const uint32_t raw=PCI::read32(d,0x10+bar*4);
    if(!raw||raw==0xffffffffu||(raw&1u))return false;
    const uint32_t type=(raw>>1)&3u;
    if(type!=0&&type!=2)return false;
    if(type==2&&(bar>=5||PCI::read32(d,0x14+bar*4)!=0))return false;
    const uint64_t base=raw&0xfffffff0u;
    const uint32_t offset=PCI::read32(d,cap+8);
    length=PCI::read32(d,cap+12);
    if(!length)return false;
    const uint64_t start=base+offset,end=start+length;
    // Restrict device mappings to the existing supervisor-only MMIO range.
    if(start<Memory::UserAddressEnd||end>0x100000000ull||end<=start)return false;
    const auto root=Memory::VirtualMemory::kernel_directory();
    if(!root)return false;
    const uint32_t first=static_cast<uint32_t>(start>>12);
    const uint32_t last=static_cast<uint32_t>((end-1)>>12);
    for(uint32_t page=first;;++page){
        const uintptr_t p=page<<12;
        const auto mapping=Memory::VirtualMemory::translate(root,p);
        if(!mapping.present||mapping.user||!mapping.writable||mapping.physical!=p)return false;
        if(page==last)break;
    }
    address=static_cast<uintptr_t>(start);
    return true;
}
}

bool VirtioPCI::discover(const PCIDevice& d,VirtioPCITransport& t){
    t={};
    if(d.vendor!=0x1af4||d.device!=0x1050)return false;
    if(!(PCI::read16(d,6)&0x10u))return false;
    uint8_t cap=PCI::read8(d,0x34)&0xfcu;
    uint64_t visited=0;
    for(unsigned steps=0;cap>=0x40&&steps<48;++steps){
        const uint64_t bit=1ull<<(cap>>2);
        if(visited&bit)return false;
        visited|=bit;
        const uint8_t next=PCI::read8(d,cap+1)&0xfcu;
        if(PCI::read8(d,cap)==9&&cap<=0xf0){
            const uint8_t size=PCI::read8(d,cap+2);
            const uint8_t type=PCI::read8(d,cap+3);
            if(size>=16&&unsigned(cap)+size<=256&&type>=1&&type<=4){
                uintptr_t address=0;
                uint32_t length=0;
                if(map_capability(d,cap,address,length)){
                    if(type==1&&length>=sizeof(VirtioCommonConfig)&&!(address&3u)){
                        t.common=reinterpret_cast<volatile VirtioCommonConfig*>(address);
                    }else if(type==2&&size>=20){
                        t.notify_base=address;
                        t.notify_length=length;
                        t.notify_multiplier=PCI::read32(d,cap+16);
                    }else if(type==3){
                        t.isr=reinterpret_cast<volatile uint8_t*>(address);
                    }else if(type==4){
                        t.device_config=reinterpret_cast<volatile uint8_t*>(address);
                        t.device_config_length=length;
                    }
                }
            }
        }
        if(!next)break;
        cap=next;
    }
    if(!t.common||!t.notify_base||t.notify_length<2||!t.isr)return false;
    t.original_command=PCI::read16(d,4);
    return true;
}

bool VirtioPCI::reset(VirtioPCITransport& t){
    if(!t.common)return false;
    t.common->device_status=0;
    for(unsigned i=0;i<1000000u;++i){
        if(t.common->device_status==0)return true;
        asm volatile("pause":::"memory");
    }
    return false;
}

bool VirtioPCI::negotiate(VirtioPCITransport& t){
    if(!reset(t))return false;
    auto* c=t.common;
    c->device_status=1;
    c->device_status=3;
    c->device_feature_select=1;
    if(!(c->device_feature&1u))return false;
    c->driver_feature_select=0;
    c->driver_feature=0;
    c->driver_feature_select=1;
    c->driver_feature=1;
    c->device_status=11;
    if(!(c->device_status&8u))return false;
    c->msix_config=0xffffu;
    return c->num_queues>=2;
}

bool VirtioPCI::notify(VirtioPCITransport& t,uint16_t queue,uint16_t offset){
    const uint64_t displacement=uint64_t(offset)*t.notify_multiplier;
    if(displacement+2>t.notify_length)return false;
    const uintptr_t address=t.notify_base+static_cast<uint32_t>(displacement);
    if(address&1u)return false;
    asm volatile("":::"memory");
    *reinterpret_cast<volatile uint16_t*>(address)=queue;
    return true;
}

}
}
