#include "sdhci.h"
#include "../platform/pci.h"
#include "../platform/mmio_range.h"
#include "../memory/virtual_memory.h"

namespace YuanxiangOS::Net::SDHCI {
namespace {
using Platform::PCI;
using Platform::PCIDevice;
using Memory::VirtualMemory;
constexpr uint32_t RegisterBytes = 256;

bool safe_registers(const PCIDevice& device, uintptr_t& address) {
    // Do not probe BAR sizes, enable PCI decoding or alter controller state.
    if (!(PCI::read16(device, 4) & 2u)) return false;
    const uint32_t bar = PCI::read32(device, 0x10);
    if (!bar || bar == UINT32_MAX || (bar & 1u)) return false;
    const uint32_t type = (bar >> 1) & 3u;
    if (type != 0 && type != 2) return false;
    if (type == 2 && PCI::read32(device, 0x14) != 0) return false;
    const uint64_t base = bar & 0xfffffff0u;
    if ((base & 255u) || !Platform::supported_mmio_range(base, RegisterBytes)) return false;
    const uintptr_t root = VirtualMemory::kernel_directory();
    if (!root) return false;
    const auto map = VirtualMemory::translate(root, static_cast<uintptr_t>(base));
    if (!map.present || map.user || map.physical != base) return false;
    const auto last = VirtualMemory::translate(root, static_cast<uintptr_t>(base + RegisterBytes - 1));
    if (!last.present || last.user || last.physical != base + RegisterBytes - 1) return false;
    address = static_cast<uintptr_t>(base);
    return true;
}
}

bool discover(HostInfo& host) {
    host = {};
    PCIDevice devices[64];
    const uint32_t count = PCI::find_class_devices(0x08, devices, 64);
    for (uint32_t i = 0; i != count; ++i) {
        const auto& device = devices[i];
        if (device.subclass != 0x05) continue;
        const uint8_t interface = PCI::read8(device, 0x09);
        if (interface != 0 && interface != 1) continue;
        uintptr_t base = 0;
        if (!safe_registers(device, base)) continue;
        const uint16_t version = *reinterpret_cast<const volatile uint16_t*>(base + 0xfe);
        if (version == UINT16_MAX) continue;
        const uint32_t capabilities = *reinterpret_cast<const volatile uint32_t*>(base + 0x40);
        if (capabilities == UINT32_MAX) continue;
        const uint32_t state = *reinterpret_cast<const volatile uint32_t*>(base + 0x24);
        if (state == UINT32_MAX) continue;
        host = {device.bus, device.slot, device.function, device.vendor, device.device,
                base, version, capabilities, state};
        return true;
    }
    return false;
}

}
