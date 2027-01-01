#ifndef YUANXIANGOS_PLATFORM_MSI_MESSAGE_H
#define YUANXIANGOS_PLATFORM_MSI_MESSAGE_H

#include <stdint.h>

namespace YuanxiangOS::Platform::Msi {

constexpr uint8_t FirstVector = 0x50;
constexpr uint8_t LastVector = 0x5f;
constexpr uint8_t VectorCount = LastVector - FirstVector + 1;

constexpr bool valid_vector(uint32_t vector) {
    return vector >= FirstVector && vector <= LastVector;
}

struct Message {
    uint32_t address_low;
    uint32_t address_high;
    uint32_t data;
};

// Conventional xAPIC physical destination, fixed delivery, edge trigger.
// This encoder does not authorize a device or program PCI hardware.
// Interrupt remapping and x2APIC extended destinations are unsupported.
constexpr bool encode_message(uint32_t destination, uint32_t vector, Message& result) {
    result = {};
    if (destination >= 255u || !valid_vector(vector)) return false;
    result.address_low = 0xfee00000u | (destination << 12u);
    result.address_high = 0;
    result.data = vector;
    return true;
}

}
#endif
