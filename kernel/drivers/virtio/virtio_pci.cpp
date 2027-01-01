#include "virtio_pci.h"
#include "../../platform/mmio_range.h"
#if defined(__x86_64__)
#include "../../platform/pci_msi_capability.h"
#endif
#include "../../memory/device_mmio.h"
#include "../../port.h"
#include "../../memory/virtual_memory.h"
#include "../../platform/monotonic_deadline.h"

namespace YuanxiangOS {
namespace Virtio {
using Platform::PCI;
using Platform::supported_mmio_range;
namespace {

void diagnostic_text(const char* text){
    while(*text){
        unsigned spin=0;
        while(!(inb(0x3fd)&0x20u)&&spin<10000u)++spin;
        if(spin==10000u)return;
        outb(0x3f8,static_cast<uint8_t>(*text++));
    }
}
void diagnostic_hex(uint64_t value){
    constexpr char digits[]="0123456789abcdef";
    char text[19]={'0','x'};
    for(unsigned i=0;i<16;++i)text[2+i]=digits[(value>>(60-4*i))&15u];
    diagnostic_text(text);
}

struct ResourceMapping {
    Platform::PCIMemoryResource resource;
    uintptr_t virtual_base;
    bool inspected;
    bool valid;
};

bool map_capability(const PCIDevice& d,VirtioPCITransport& t,uint8_t cap,ResourceMapping (&resources)[6],uintptr_t& address,uint32_t& length){
#if !defined(__x86_64__)
    (void)t;
#endif
    const uint8_t bar=PCI::read8(d,cap+4);
    diagnostic_text("[VIRTIO-PCI] Capability offset=");diagnostic_hex(cap);
    diagnostic_text(" type=");diagnostic_hex(PCI::read8(d,cap+3));
    diagnostic_text(" bar=");diagnostic_hex(bar);
    diagnostic_text("\r\n");
    if(bar>=6)return false;
    auto& cached=resources[bar];
    if(!cached.inspected){
        cached.inspected=true;
        cached.valid=PCI::memory_resource(d,bar,cached.resource);
#if defined(__x86_64__)
        if(cached.valid && !Platform::devices().add_resource(t.registry_id,t.registry_driver,bar,cached.resource)){
            cached.valid=false;
            diagnostic_text("[DEVICE] VirtIO BAR claim rejected\r\n");
        }
#endif
        if(!cached.valid){
            diagnostic_text("[VIRTIO-PCI] BAR resource probe rejected\r\n");
            return false;
        }
        diagnostic_text("[VIRTIO-PCI] BAR resource base=");diagnostic_hex(cached.resource.base);
        diagnostic_text(" length=");diagnostic_hex(cached.resource.length);
        diagnostic_text("\r\n");
    }
    if(!cached.valid)return false;
    const auto& resource=cached.resource;
    const uint64_t offset=PCI::read32(d,cap+8);
    length=PCI::read32(d,cap+12);
    if(!length||offset>=resource.length||uint64_t(length)>resource.length-offset){
        diagnostic_text("[VIRTIO-PCI] Capability exceeds BAR resource\r\n");
        return false;
    }
    const uint64_t start=resource.base+offset;
    constexpr uint64_t LowLimit=0x100000000ULL;
    if(resource.base>=LowLimit){
#if defined(__x86_64__)
        if(!cached.virtual_base){
            cached.virtual_base=Memory::VirtualMemory::map_device_mmio(resource.base,resource.length);
            if(!cached.virtual_base){
                diagnostic_text("[VIRTIO-PCI] High MMIO resource rejected\r\n");
                cached.valid=false;
                return false;
            }
            diagnostic_text("[VIRTIO-PCI] High MMIO mapped physical=");diagnostic_hex(resource.base);
            diagnostic_text(" virtual=");diagnostic_hex(cached.virtual_base);
            diagnostic_text(" bytes=");diagnostic_hex(resource.length);
            diagnostic_text("\r\n");
        }
        address=cached.virtual_base+static_cast<uintptr_t>(offset);
        const auto root=Memory::VirtualMemory::kernel_directory();
        const uintptr_t first=address&~uintptr_t(4095u);
        const uintptr_t last=(address+length-1u)&~uintptr_t(4095u);
        const uint64_t physical_first=start&~0xfffULL;
        for(uintptr_t p=first;;p+=4096u){
            const auto mapping=Memory::VirtualMemory::translate(root,p);
            if(!mapping.present||mapping.user||!mapping.writable||mapping.physical!=physical_first+(p-first)||
               !Memory::VirtualMemory::mmio_mapping(p))return false;
            if(p==last)break;
        }
        return true;
#else
        return false;
#endif
    }
    if(resource.length>LowLimit-resource.base)return false;
#if defined(__x86_64__)
    if(!Memory::validate_device_mmio(start,length)){
        diagnostic_text("[VIRTIO-PCI] Low MMIO resource rejected\r\n");
        return false;
    }
#else
    if(!supported_mmio_range(start,length))return false;
#endif
    const auto root=Memory::VirtualMemory::kernel_directory();
    if(!root)return false;
    const uint64_t first=start&~0xfffULL;
    const uint64_t last=(start+length-1ULL)&~0xfffULL;
    for(uint64_t p=first;;p+=4096u){
        const auto mapping=Memory::VirtualMemory::translate(root,static_cast<uintptr_t>(p));
        if(!mapping.present||mapping.user||!mapping.writable||mapping.physical!=p)return false;
        if(p==last)break;
    }
    address=static_cast<uintptr_t>(start);
    return true;
}
}

namespace {
bool discover_transport(const PCIDevice& d,VirtioPCITransport& t,uint16_t device_id){
    if(device_id<0x1040u||device_id>0x107fu)return false;
    if(d.vendor!=0x1af4||d.device!=device_id)return false;
    diagnostic_text("[VIRTIO-PCI] PCI status=");diagnostic_hex(PCI::read16(d,6));
    diagnostic_text(" command=");diagnostic_hex(PCI::read16(d,4));
    diagnostic_text(" capability_pointer=");diagnostic_hex(PCI::read8(d,0x34));diagnostic_text("\r\n");
    for(unsigned bar=0;bar<6;++bar){
        diagnostic_text("[VIRTIO-PCI] BAR index=");diagnostic_hex(bar);
        diagnostic_text(" value=");diagnostic_hex(PCI::read32(d,0x10+bar*4));diagnostic_text("\r\n");
    }
    if(!(PCI::read16(d,6)&0x10u))return false;
    uint8_t cap=PCI::read8(d,0x34)&0xfcu;
    ResourceMapping resources[6]{};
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
                if(type==2&&size<20)return false;
                if((type==1&&t.common)||(type==2&&t.notify_base)||
                   (type==3&&t.isr)||(type==4&&t.device_config))return false;
                uintptr_t address=0;
                uint32_t length=0;
                if(map_capability(d,t,cap,resources,address,length)){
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
    if(!t.common||!t.notify_base||t.notify_length<2||!t.isr){
        diagnostic_text("[VIRTIO-PCI] Required capabilities missing common=");diagnostic_hex(reinterpret_cast<uintptr_t>(t.common));
        diagnostic_text(" notify=");diagnostic_hex(t.notify_base);
        diagnostic_text(" notify_length=");diagnostic_hex(t.notify_length);
        diagnostic_text(" isr=");diagnostic_hex(reinterpret_cast<uintptr_t>(t.isr));
        diagnostic_text("\r\n");
        return false;
    }
#if defined(__x86_64__)
    // MSI-X may use a different BAR from the VirtIO transport capabilities.
    // Register its resources during the exclusive Probing state, never by
    // sizing BARs after the device has become Active or started DMA.
    Platform::Msi::Capabilities message_caps{};
    const auto read8 = [&](unsigned offset) { return PCI::read8(d, uint8_t(offset)); };
    const auto read16 = [&](unsigned offset) { return PCI::read16(d, uint8_t(offset)); };
    const auto read32 = [&](unsigned offset) { return PCI::read32(d, uint8_t(offset)); };
    if (Platform::Msi::discover(read8, read16, read32, message_caps) && message_caps.msix.offset &&
        !(message_caps.msix.control & 0x8000u) &&
        !(message_caps.msi.offset && (message_caps.msi.control & 1u))) {
        const auto claim_message_bar = [&](uint8_t bar) {
            if (bar >= 6u) return false;
            auto& cached = resources[bar];
            if (cached.inspected) return cached.valid;
            cached.inspected = true;
            cached.valid = PCI::memory_resource(d, bar, cached.resource);
            if (cached.valid)
                cached.valid = Platform::devices().add_resource(t.registry_id, t.registry_driver, bar, cached.resource);
            return cached.valid;
        };
        const auto& cap = message_caps.msix;
        if (claim_message_bar(cap.table_bar) && claim_message_bar(cap.pending_bar) &&
            Platform::Msi::valid_msix_ranges(cap, resources[cap.table_bar].resource.length,
                                                  resources[cap.pending_bar].resource.length)) {
            diagnostic_text("[VIRTIO-PCI] MSI-X RESOURCES VALIDATED\r\n");
        } else {
            diagnostic_text("[VIRTIO-PCI] MSI-X RESOURCES UNAVAILABLE\r\n");
        }
    }
#endif
    t.original_command=PCI::read16(d,4);
    diagnostic_text("[VIRTIO-PCI] Transport discovered device=");
    diagnostic_hex(d.device);
    diagnostic_text(" common=");
    diagnostic_hex(reinterpret_cast<uintptr_t>(t.common));
    diagnostic_text(" notify=");
    diagnostic_hex(t.notify_base);
    diagnostic_text("\r\n");
    return true;
}

}

bool VirtioPCI::discover(const PCIDevice& d,VirtioPCITransport& t,uint16_t device_id){
#if defined(__x86_64__)
    if(t.registry_id)return false;
#endif
    t={};
    if(d.vendor!=0x1af4 || d.device!=device_id)return false;
#if defined(__x86_64__)
    Platform::DriverKind driver=Platform::DriverKind::None;
    switch(device_id){
        case 0x1041:driver=Platform::DriverKind::VirtioNet;break;
        case 0x1042:driver=Platform::DriverKind::VirtioBlk;break;
        case 0x1050:driver=Platform::DriverKind::VirtioGpu;break;
        default:return false;
    }
    if(!PCI::initialize_inventory())return false;
    const auto id=Platform::devices().find(d);
    if(!id || !Platform::devices().begin_probe(id,driver))return false;
    t.registry_id=id;
    t.registry_driver=driver;
#endif
    if(discover_transport(d,t,device_id))return true;
    // Discovery may have attempted BAR sizing. Retain ownership if its
    // failure cannot establish that the original hardware state is safe.
    release_binding(t,false,true);
    return false;
}

bool VirtioPCI::activate_binding(VirtioPCITransport& t){
#if defined(__x86_64__)
    if(!t.registry_id || !Platform::devices().activate(t.registry_id,t.registry_driver))return false;
    diagnostic_text("[DEVICE] ACTIVE VirtIO id=");diagnostic_hex(t.registry_id);
    diagnostic_text(" driver=");diagnostic_hex(static_cast<uint8_t>(t.registry_driver));diagnostic_text("\r\n");
#else
    (void)t;
#endif
    return true;
}

void VirtioPCI::release_binding(VirtioPCITransport& t,bool quiesced,bool failed){
#if defined(__x86_64__)
    if(!t.registry_id)return;
    const bool released=failed
        ? Platform::devices().fail(t.registry_id,t.registry_driver,Platform::DeviceError::TransportFailed,quiesced)
        : Platform::devices().stop(t.registry_id,t.registry_driver,quiesced);
    if(released){
        diagnostic_text(quiesced ? "[DEVICE] VirtIO binding released\r\n" : "[DEVICE] VirtIO binding quarantined\r\n");
        t.registry_id=Platform::InvalidDeviceId;
        t.registry_driver=Platform::DriverKind::None;
    }
#else
    (void)t;(void)quiesced;(void)failed;
#endif
}

bool VirtioPCI::reset(VirtioPCITransport& t){
    if(!t.common)return false;
    t.common->device_status=0;
    const Platform::MonotonicDeadline deadline(500);
    for(unsigned i=0;i<20000000u;++i){
        if(t.common->device_status==0)return true;
        if(deadline.expired())break;
        asm volatile("pause":::"memory");
    }
    return false;
}

bool VirtioPCI::negotiate(VirtioPCITransport& t,uint16_t minimum_queues,uint32_t required_device_features,uint32_t optional_device_features,uint32_t* negotiated_features){
    if(negotiated_features)*negotiated_features=0;
    // Only device-specific feature bits are supported by this transport.
    // Packed rings and other transport extensions remain disabled.
    if(!minimum_queues||((required_device_features|optional_device_features)&0xf0000000u))return false;
    if(!reset(t))return false;
    auto* c=t.common;
    c->device_status=1;
    c->device_status=3;
    c->device_feature_select=1;
    if(!(c->device_feature&1u))return false;
    c->device_feature_select=0;
    const uint32_t offered=c->device_feature;
    if((offered&required_device_features)!=required_device_features)return false;
    const uint32_t selected=required_device_features|(offered&optional_device_features);
    c->driver_feature_select=0;
    c->driver_feature=selected;
    c->driver_feature_select=1;
    c->driver_feature=1;
    c->device_status=11;
    if(!(c->device_status&8u))return false;
    c->msix_config=0xffffu;
    if(c->num_queues<minimum_queues)return false;
    if(negotiated_features)*negotiated_features=selected;
    return true;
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
