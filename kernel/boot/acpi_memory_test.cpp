#include "acpi_memory.h"

namespace YuanxiangOS::Boot::ACPI {
namespace {
MultibootMemoryMapEntry entries[4];
}

bool memory_self_test() {
    MultibootInfo info = {};
    const uintptr_t map = reinterpret_cast<uintptr_t>(entries);
    if (map > UINT32_MAX) return false;
    info.flags = MultibootMemoryMapFlag;
    info.mmap_addr = static_cast<uint32_t>(map);
    info.mmap_length = 3 * sizeof(MultibootMemoryMapEntry);
    entries[0] = {20, 0x100000, 0x10000, 1};
    entries[1] = {20, 0x200000, 0x10000, 3};
    entries[2] = {20, 0x300000, 0x10000, 4};
    if (!firmware_span(info, 0x200000, 36)) return false;
    if (!firmware_span(info, 0x20fff0, 16)) return false;
    if (!firmware_span(info, 0x300000, 4096)) return false;
    if (firmware_span(info, 0x100000, 36)) return false;
    if (firmware_span(info, 0xf0000000, 36)) return false;
    if (firmware_span(info, 0x20fff0, 17)) return false;
    if (firmware_span(info, 0x200000, 0)) return false;
    if (firmware_span(info, 0, 36)) return false;
    if (firmware_span(info, 0xffffffffULL, 36)) return false;
    info.mmap_length = 4 * sizeof(MultibootMemoryMapEntry);
    entries[3] = {20, 0x200010, 16, 2};
    if (firmware_span(info, 0x200000, 36)) return false;
    if (!firmware_span(info, 0x200040, 36)) return false;
    entries[3] = {20, UINT64_MAX - 8, 16, 3};
    if (firmware_span(info, 0x200000, 36)) return false;
    info.mmap_length = 3 * sizeof(MultibootMemoryMapEntry);
    entries[2].size = 19;
    if (firmware_span(info, 0x200000, 36)) return false;
    entries[2].size = 20;
    --info.mmap_length;
    if (firmware_span(info, 0x200000, 36)) return false;
    info.mmap_length = 3 * sizeof(MultibootMemoryMapEntry);
    info.flags = 0;
    if (firmware_span(info, 0x200000, 36)) return false;
    return true;
}
}
