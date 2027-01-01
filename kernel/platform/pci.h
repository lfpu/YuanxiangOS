#ifndef YUANXIANGOS_PLATFORM_PCI_H
#define YUANXIANGOS_PLATFORM_PCI_H
#include <stdint.h>
namespace YuanxiangOS {
namespace Platform {
struct PCIDevice {
    uint8_t bus,slot,function;
    uint16_t vendor,device;
    uint8_t class_code,subclass;
};
struct PCIMemoryResource {
    uint64_t base;
    uint64_t length;
    bool address64;
    bool prefetchable;
};

class PCI {
public:
    static uint32_t read32(uint8_t bus,uint8_t slot,uint8_t function,uint8_t offset);
    static uint8_t read8(const PCIDevice& device,uint8_t offset);
    static uint16_t read16(const PCIDevice& device,uint8_t offset);
    static uint32_t read32(const PCIDevice& device,uint8_t offset);
    static void write16(const PCIDevice& device,uint8_t offset,uint16_t value);
    static void write32(const PCIDevice& device,uint8_t offset,uint32_t value);
    // Probe a firmware-assigned memory BAR before the driver claims it.
    // Temporarily disable decoding and bus mastering, then restore all registers.
    // Single-core boot/main context only; never probe an active driver resource.
    static bool memory_resource(const PCIDevice& device,uint8_t bar,PCIMemoryResource& resource);
    static uint32_t find_class_devices(uint8_t class_code, PCIDevice* output, uint32_t capacity);
#if defined(__x86_64__)
    static bool initialize_inventory();
    // Explicit main-context diagnostic scan. Reads PCI configuration only.
    // Does not stop drivers, resize BARs, recycle IDs or reclaim DMA.
    struct InventoryReport {
        uint32_t present;
        uint32_t missing;
        uint32_t identity_changed;
        uint32_t discovered;
        uint32_t rejected;
    };
    static bool rescan_inventory(InventoryReport& report);
#endif
    static uint32_t find_display_devices(PCIDevice* output,uint32_t capacity);
};
}
}
#endif
