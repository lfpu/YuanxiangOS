#include "pci.h"
#include "../arch/x86/interrupt_state.h"

namespace GraphOS {
namespace Graphics {
uint32_t PCI::read32(uint8_t bus,uint8_t slot,uint8_t function,uint8_t offset){
    if(slot>=32||function>=8)return 0xffffffffu;
    const uint32_t address=0x80000000u|(uint32_t(bus)<<16)|(uint32_t(slot)<<11)|(uint32_t(function)<<8)|(offset&0xfcu);
    uint32_t value;
    const auto flags = GraphOS::X86::save_and_disable_interrupts();
    asm volatile("outl %0,%1"::"a"(address),"Nd"(uint16_t(0xCF8)));
    asm volatile("inl %1,%0":"=a"(value):"Nd"(uint16_t(0xCFC)));
    GraphOS::X86::restore_interrupts(flags);
    return value;
}

uint32_t PCI::find_display_devices(PCIDevice* output,uint32_t capacity){
    return find_class_devices(3,output,capacity);
}

uint32_t PCI::find_class_devices(uint8_t class_code,PCIDevice* output,uint32_t capacity){
    if(!output||!capacity)return 0;
    uint32_t count=0;
    for(unsigned bus=0;bus<256;++bus){
        for(unsigned slot=0;slot<32;++slot){
            if((read32(bus,slot,0,0)&0xffffu)==0xffffu)continue;
            const unsigned functions=(read32(bus,slot,0,0x0c)&0x00800000u)?8:1;
            for(unsigned function=0;function<functions;++function){
                const uint32_t id=read32(bus,slot,function,0);
                if((id&0xffffu)==0xffffu)continue;
                const uint32_t type=read32(bus,slot,function,8);
                const uint8_t cls=static_cast<uint8_t>(type>>24);
                const uint8_t sub=static_cast<uint8_t>(type>>16);
                if(cls!=class_code)continue;
                output[count++]={static_cast<uint8_t>(bus),static_cast<uint8_t>(slot),static_cast<uint8_t>(function),static_cast<uint16_t>(id),static_cast<uint16_t>(id>>16),cls,sub};
                if(count==capacity)return count;
            }
        }
    }
    return count;
}
}
}

namespace GraphOS {
namespace Graphics {
uint32_t PCI::read32(const PCIDevice& d,uint8_t offset){
    return read32(d.bus,d.slot,d.function,offset);
}
uint8_t PCI::read8(const PCIDevice& d,uint8_t offset){
    return static_cast<uint8_t>(read32(d,offset)>>((offset&3u)*8u));
}
uint16_t PCI::read16(const PCIDevice& d,uint8_t offset){
    if(offset&1u)return 0xffffu;
    return static_cast<uint16_t>(read32(d,offset)>>((offset&2u)*8u));
}
void PCI::write16(const PCIDevice& d,uint8_t offset,uint16_t value){
    if(d.slot>=32||d.function>=8||(offset&1u))return;
    const uint32_t address=0x80000000u|(uint32_t(d.bus)<<16)|(uint32_t(d.slot)<<11)|(uint32_t(d.function)<<8)|(offset&0xfcu);
    const uint16_t port=uint16_t(0xCFC+(offset&2u));
    const auto flags = GraphOS::X86::save_and_disable_interrupts();
    asm volatile("outl %0,%1"::"a"(address),"Nd"(uint16_t(0xCF8)));
    asm volatile("outw %0,%1"::"a"(value),"Nd"(port):"memory");
    GraphOS::X86::restore_interrupts(flags);
}
}
}
