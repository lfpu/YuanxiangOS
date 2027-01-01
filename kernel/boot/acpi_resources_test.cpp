#include "acpi_resources.h"

namespace YuanxiangOS::Boot::ACPI {

bool resource_self_test() {
    MemoryResource resource = {};
    // Synthetic FixedMemory32 descriptor, not a real hardware address.
    const uint8_t valid[] = {0x86, 9, 0, 1, 0, 0, 0x10, 0xfe, 0, 0x10, 0, 0, 0x79, 0};
    if (!parse_memory_resource(valid, sizeof(valid), resource)) return false;
    if (resource.base != 0xfe100000ULL || resource.length != 4096 || !resource.writable) return false;
    for (uint32_t i = 0; i < sizeof(valid); ++i) {
        if (parse_memory_resource(valid, i, resource)) return false;
    }
    uint8_t modified[sizeof(valid)];
    for (unsigned i = 0; i < sizeof(valid); ++i) modified[i] = valid[i];
    modified[3] = 0;
    if (!parse_memory_resource(modified, sizeof(modified), resource) || resource.writable) return false;
    modified[3] = 1;
    modified[1] = 8;
    if (parse_memory_resource(modified, sizeof(modified), resource)) return false;
    modified[1] = 9;
    modified[9] = 0;
    if (parse_memory_resource(modified, sizeof(modified), resource)) return false;
    modified[9] = 0x10;
    modified[4] = 0xff;
    modified[5] = 0xff;
    modified[6] = 0xff;
    modified[7] = 0xff;
    if (parse_memory_resource(modified, sizeof(modified), resource)) return false;
    for (unsigned i = 0; i < sizeof(valid); ++i) modified[i] = valid[i];
    modified[13] = 1;
    if (parse_memory_resource(modified, sizeof(modified), resource)) return false;
    modified[13] = 0;
    uint8_t sum = 0;
    for (uint8_t value : modified) sum += value;
    modified[13] = static_cast<uint8_t>(0u - sum);
    if (!parse_memory_resource(modified, sizeof(modified), resource)) return false;
    uint8_t duplicate[26] = {};
    for (unsigned i = 0; i < 12; ++i) {
        duplicate[i] = valid[i];
        duplicate[12 + i] = valid[i];
    }
    duplicate[24] = 0x79;
    if (parse_memory_resource(duplicate, sizeof(duplicate), resource)) return false;
    if (parse_memory_resource(nullptr, 14, resource)) return false;
    return true;
}
}
