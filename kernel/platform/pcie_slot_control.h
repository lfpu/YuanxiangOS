#ifndef YUANXIANGOS_PLATFORM_PCIE_SLOT_CONTROL_H
#define YUANXIANGOS_PLATFORM_PCIE_SLOT_CONTROL_H

#include <stdint.h>

namespace YuanxiangOS::Platform::PCIeSlot {

constexpr uint8_t CapabilityId = 0x10;
constexpr uint8_t DeviceTypeRootPort = 4;
constexpr uint8_t SlotCapabilitiesOffset = 0x14;
constexpr uint8_t SlotControlOffset = 0x18;
constexpr uint8_t SlotStatusOffset = 0x1a;
constexpr uint32_t PowerControllerPresent = 1u << 1;
constexpr uint32_t HotplugSurprise = 1u << 5;
constexpr uint32_t HotplugCapable = 1u << 6;
constexpr uint16_t PowerControllerOff = 1u << 10;
constexpr uint16_t PresenceDetectState = 1u << 6;
constexpr uint16_t PresenceDetectChanged = 1u << 3;
constexpr uint16_t CommandCompleted = 1u << 4;
constexpr uint16_t AttentionButtonPressed = 1u << 0;
constexpr uint16_t PowerFaultDetected = 1u << 1;
constexpr uint16_t MrlSensorChanged = 1u << 2;
constexpr uint16_t DataLinkStateChanged = 1u << 8;

struct Capability {
    uint8_t offset;
    uint32_t slot_capabilities;
};

// Pure configuration-space validation. The reader must not modify hardware.
// First implementation supports conventional capability lists on PCI bridges.
template<class Read8, class Read16, class Read32>
bool discover(Read8 read8, Read16 read16, Read32 read32, Capability& result) {
    result = {};
    const uint16_t vendor = read16(0);
    if (!vendor || vendor == UINT16_MAX) return false;
    if ((read8(0x0e) & 0x7fu) != 1u || !(read16(6) & 0x10u)) return false;
    uint8_t pointer = read8(0x34);
    uint64_t visited = 0;
    Capability candidate{};
    while (pointer) {
        if (pointer < 0x40 || pointer > 0xfc || (pointer & 3u)) return false;
        const uint64_t bit = uint64_t(1) << (pointer / 4u);
        if (visited & bit) return false;
        visited |= bit;
        if (read8(pointer) == CapabilityId) {
            if (candidate.offset || pointer > 0xe4) return false;
            const uint16_t flags = read16(pointer + 2u);
            const uint8_t version = flags & 0xfu;
            const uint8_t type = (flags >> 4u) & 0xfu;
            if (!version || type != DeviceTypeRootPort || !(flags & 0x100u)) return false;
            const uint32_t slot = read32(pointer + SlotCapabilitiesOffset);
            if (slot == UINT32_MAX || !(slot & HotplugCapable) || !(slot & PowerControllerPresent)) return false;
            candidate = {pointer, slot};
        }
        pointer = read8(pointer + 1u);
    }
    if (!candidate.offset) return false;
    result = candidate;
    return true;
}

// A populated, powered-off slot may be powered on only after the caller
// independently establishes exclusive ownership of the test topology.
constexpr bool power_on_required(uint16_t control, uint16_t status) {
    return control != UINT16_MAX && status != UINT16_MAX &&
           (control & PowerControllerOff) && (status & PresenceDetectState);
}

// Attention Button Pressed is a request, not permission to remove a
// device. The caller must separately establish resource quiescence.
constexpr bool removal_requested(uint16_t control, uint16_t status) {
    return control != UINT16_MAX && status != UINT16_MAX &&
           !(control & PowerControllerOff) &&
           (status & PresenceDetectState) &&
           (status & AttentionButtonPressed) &&
           !(status & PowerFaultDetected);
}

// Encode only the slot power-controller bit. The caller owns validation,
// resource quiescence, topology selection and actual register access.
constexpr uint16_t power_control_value(uint16_t original, bool power_on) {
    return power_on ? uint16_t(original & ~PowerControllerOff) :
                      uint16_t(original | PowerControllerOff);
}

}
#endif
