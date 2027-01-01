#include "pci.h"
#if defined(__x86_64__)
#include "device_registry.h"
#include "../port.h"
#endif
#include "../arch/x86/interrupt_state.h"

namespace YuanxiangOS {
namespace Platform {
uint32_t PCI::read32(uint8_t bus,uint8_t slot,uint8_t function,uint8_t offset){
    if(slot>=32||function>=8)return 0xffffffffu;
    const uint32_t address=0x80000000u|(uint32_t(bus)<<16)|(uint32_t(slot)<<11)|(uint32_t(function)<<8)|(offset&0xfcu);
    uint32_t value;
    const auto flags = YuanxiangOS::X86::save_and_disable_interrupts();
    asm volatile("outl %0,%1"::"a"(address),"Nd"(uint16_t(0xCF8)));
    asm volatile("inl %1,%0":"=a"(value):"Nd"(uint16_t(0xCFC)));
    YuanxiangOS::X86::restore_interrupts(flags);
    return value;
}

uint32_t PCI::find_display_devices(PCIDevice* output,uint32_t capacity){
    return find_class_devices(3,output,capacity);
}

#if defined(__x86_64__)
namespace {
bool inventory_initialized = false;
bool inventory_complete = false;
void inventory_log(const char* text) {
    while (*text) {
        unsigned spin = 0;
        while (!(inb(0x3fd) & 0x20u) && spin < 10000u) ++spin;
        if (spin == 10000u) return;
        outb(0x3f8, static_cast<uint8_t>(*text++));
    }
}
}

bool PCI::initialize_inventory() {
    if (inventory_initialized) return inventory_complete;
    bool complete = true;
    for (unsigned bus = 0; bus < 256; ++bus) {
        for (unsigned slot = 0; slot < 32; ++slot) {
            if ((read32(bus, slot, 0, 0) & 0xffffu) == 0xffffu) continue;
            const unsigned functions = (read32(bus, slot, 0, 0x0c) & 0x00800000u) ? 8 : 1;
            for (unsigned function = 0; function < functions; ++function) {
                const uint32_t id = read32(bus, slot, function, 0);
                if ((id & 0xffffu) == 0xffffu) continue;
                const uint32_t type = read32(bus, slot, function, 8);
                const PCIDevice pci{static_cast<uint8_t>(bus), static_cast<uint8_t>(slot),
                    static_cast<uint8_t>(function), static_cast<uint16_t>(id),
                    static_cast<uint16_t>(id >> 16), static_cast<uint8_t>(type >> 24),
                    static_cast<uint8_t>(type >> 16)};
                if (!devices().discover(pci)) complete = false;
            }
        }
    }
    inventory_complete = complete;
    inventory_initialized = true;
    if (complete) devices().enable_events();
    inventory_log(complete ? "[DEVICE] PCI INVENTORY READY\r\n" : "[DEVICE] PCI INVENTORY INCOMPLETE\r\n");
    return complete;
}

bool PCI::rescan_inventory(InventoryReport& report) {
    report = {};
    if (!initialize_inventory()) return false;
    const uint32_t original_count = devices().count();
    // Observe every original BDF individually, including functions whose
    // function zero is no longer visible. Never modify PCI configuration.
    for (uint32_t i = 0; i < original_count; ++i) {
        DeviceRecord record{};
        if (!devices().enumerate(i, record)) return false;
        const uint32_t id = read32(record.pci, 0);
        if (uint16_t(id) == 0xffffu || uint16_t(id) == 0) {
            if (!devices().observe_presence(record.id, nullptr)) return false;
        } else {
            const uint32_t type = read32(record.pci, 8);
            const PCIDevice observed{record.pci.bus, record.pci.slot, record.pci.function,
                uint16_t(id), uint16_t(id >> 16), uint8_t(type >> 24), uint8_t(type >> 16)};
            if (!devices().observe_presence(record.id, &observed)) return false;
        }
    }
    // Append newly visible identities without changing historical IDs.
    for (unsigned bus = 0; bus < 256; ++bus) {
        for (unsigned slot = 0; slot < 32; ++slot) {
            const uint16_t vendor = uint16_t(read32(bus, slot, 0, 0));
            if (!vendor || vendor == 0xffffu) continue;
            const unsigned functions = (read32(bus, slot, 0, 0x0c) & 0x00800000u) ? 8 : 1;
            for (unsigned function = 0; function < functions; ++function) {
                const uint32_t id = read32(bus, slot, function, 0);
                if (!uint16_t(id) || uint16_t(id) == 0xffffu) continue;
                const uint32_t type = read32(bus, slot, function, 8);
                const PCIDevice observed{uint8_t(bus), uint8_t(slot), uint8_t(function),
                    uint16_t(id), uint16_t(id >> 16), uint8_t(type >> 24), uint8_t(type >> 16)};
                const auto existing = devices().find(observed);
                if (existing) {
                    DeviceRecord record{};
                    if (!devices().inspect(existing, record)) return false;
                    if (record.presence != DevicePresence::Present) ++report.rejected;
                    continue;
                }
                if (devices().discover(observed)) ++report.discovered;
                else ++report.rejected;
            }
        }
    }
    for (uint32_t i = 0; i < devices().count(); ++i) {
        DeviceRecord record{};
        if (!devices().enumerate(i, record)) return false;
        switch (record.presence) {
            case DevicePresence::Present: ++report.present; break;
            case DevicePresence::Missing: ++report.missing; break;
            case DevicePresence::IdentityChanged: ++report.identity_changed; break;
        }
    }
    return report.rejected == 0 && report.missing == 0 && report.identity_changed == 0;
}
#endif

uint32_t PCI::find_class_devices(uint8_t class_code,PCIDevice* output,uint32_t capacity){
#if defined(__x86_64__)
    if (!output || !capacity || !initialize_inventory()) return 0;
    uint32_t found = 0;
    for (uint32_t i = 0; i < devices().count() && found < capacity; ++i) {
        DeviceRecord record{};
        if (devices().enumerate(i, record) && record.presence == DevicePresence::Present &&
            record.pci.class_code == class_code)
            output[found++] = record.pci;
    }
    return found;
#else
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
#endif
}
}
}

namespace YuanxiangOS {
namespace Platform {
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
    const auto flags = YuanxiangOS::X86::save_and_disable_interrupts();
    asm volatile("outl %0,%1"::"a"(address),"Nd"(uint16_t(0xCF8)));
    asm volatile("outw %0,%1"::"a"(value),"Nd"(port):"memory");
    YuanxiangOS::X86::restore_interrupts(flags);
}
}
}

namespace YuanxiangOS {
namespace Platform {

void PCI::write32(const PCIDevice& d,uint8_t offset,uint32_t value) {
    if (d.slot >= 32 || d.function >= 8 || (offset & 3u)) return;
    const uint32_t address = 0x80000000u | (uint32_t(d.bus) << 16) |
        (uint32_t(d.slot) << 11) | (uint32_t(d.function) << 8) | offset;
    const auto flags = X86::save_and_disable_interrupts();
    asm volatile("outl %0,%1" :: "a"(address), "Nd"(uint16_t(0xCF8)) : "memory");
    asm volatile("outl %0,%1" :: "a"(value), "Nd"(uint16_t(0xCFC)) : "memory");
    X86::restore_interrupts(flags);
}

bool PCI::memory_resource(const PCIDevice& d,uint8_t bar,PCIMemoryResource& resource) {
    resource = {};
    if (bar >= 6 || d.slot >= 32 || d.function >= 8) return false;
#if defined(__x86_64__)
    // Destructive BAR sizing is only allowed during an exclusive probe.
    if (!devices().resource_probe_allowed(d)) return false;
#endif
    const auto flags = X86::save_and_disable_interrupts();
    const bool ok = [&]() {
        const uint32_t id = read32(d, 0);
        if (uint16_t(id) != d.vendor || uint16_t(id >> 16) != d.device) return false;
        if ((read8(d, 0x0e) & 0x7fu) != 0) return false;
        // Reject the upper half of a preceding 64-bit BAR.
        for (uint8_t i = 0; i < bar;) {
            const uint32_t value = read32(d, 0x10 + i * 4);
            const bool wide = !(value & 1u) && ((value >> 1) & 3u) == 2u;
            if (wide && i + 1 == bar) return false;
            i += wide ? 2 : 1;
        }
        const uint8_t reg = 0x10 + bar * 4;
        const uint32_t low = read32(d, reg);
        if (!low || low == UINT32_MAX || (low & 1u)) return false;
        const uint32_t type = (low >> 1) & 3u;
        if (type != 0 && type != 2) return false;
        const bool wide = type == 2;
        if (wide && bar == 5) return false;
        const uint32_t high = wide ? read32(d, reg + 4) : 0;
        const uint64_t base = (uint64_t(high) << 32) | (low & 0xfffffff0u);
        if (!base) return false;
        const uint16_t command = read16(d, 4);
        // This routine is restricted to pre-driver resource discovery.
        // Disable I/O decoding, memory decoding and DMA during sizing.
        write16(d, 4, uint16_t(command & ~7u));
        if (read16(d, 4) & 7u) {
            write16(d, 4, command);
            return false;
        }
        write32(d, reg, UINT32_MAX);
        if (wide) write32(d, reg + 4, UINT32_MAX);
        const uint32_t mask_low = read32(d, reg) & 0xfffffff0u;
        const uint32_t mask_high = wide ? read32(d, reg + 4) : UINT32_MAX;
        // Restore the firmware assignment before restoring decoding.
        if (wide) write32(d, reg + 4, high);
        write32(d, reg, low);
        const bool restored = read32(d, reg) == low && (!wide || read32(d, reg + 4) == high);
        if (!restored) return false; // Keep decoding disabled if restoration failed.
        write16(d, 4, command);
        if (read16(d, 4) != command) return false;
        const uint64_t mask = (uint64_t(mask_high) << 32) | mask_low;
        const uint64_t length = ~mask + 1ULL;
        if (!length || length < 16 || (length & (length - 1ULL)) ||
            (base & (length - 1ULL)) || length > UINT64_MAX - base) return false;
        if (mask != ~(length - 1ULL)) return false;
        if (!wide && (base >= 0x100000000ULL || length > 0x100000000ULL - base)) return false;
        resource = {base, length, wide, (low & 8u) != 0};
        return true;
    }();
    X86::restore_interrupts(flags);
    return ok;
}

}
}
