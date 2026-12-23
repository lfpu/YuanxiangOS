#ifndef GRAPHOS_GRAPHICS_PCI_H
#define GRAPHOS_GRAPHICS_PCI_H
#include <stdint.h>
namespace GraphOS {
namespace Graphics {
struct PCIDevice {
    uint8_t bus,slot,function;
    uint16_t vendor,device;
    uint8_t class_code,subclass;
};
class PCI {
public:
    static uint32_t read32(uint8_t bus,uint8_t slot,uint8_t function,uint8_t offset);
    static uint8_t read8(const PCIDevice& device,uint8_t offset);
    static uint16_t read16(const PCIDevice& device,uint8_t offset);
    static uint32_t read32(const PCIDevice& device,uint8_t offset);
    static void write16(const PCIDevice& device,uint8_t offset,uint16_t value);
    static uint32_t find_class_devices(uint8_t class_code, PCIDevice* output, uint32_t capacity);
    static uint32_t find_display_devices(PCIDevice* output,uint32_t capacity);
};
}
}
#endif
