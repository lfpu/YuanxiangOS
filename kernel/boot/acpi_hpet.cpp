#include "acpi_hpet.h"

namespace YuanxiangOS::Boot::ACPI {
namespace {
constexpr uint32_t HpetTableBytes = 56;
uint64_t little_endian(const uint8_t* bytes, unsigned count) {
    uint64_t value = 0;
    for (unsigned i = 0; i < count; ++i)
        value |= uint64_t(bytes[i]) << (i * 8u);
    return value;
}
bool hpet_signature(const char* signature) {
    return signature[0] == 'H' && signature[1] == 'P' &&
           signature[2] == 'E' && signature[3] == 'T';
}
}

bool parse_hpet(PhysicalRead read, void* context, const Table& table, HpetDescription& result) {
    result = {};
    if (!read || !hpet_signature(table.signature) || table.length != HpetTableBytes)
        return false;
    Table verified = {};
    if (!validate_table(read, context, table.address, verified) ||
        !hpet_signature(verified.signature) || verified.length != HpetTableBytes)
        return false;
    uint8_t bytes[HpetTableBytes] = {};
    if (!read(context, table.address, bytes, sizeof(bytes))) return false;
    uint8_t checksum = 0;
    for (uint8_t byte : bytes) checksum += byte;
    if (checksum || bytes[0] != 'H' || bytes[1] != 'P' || bytes[2] != 'E' || bytes[3] != 'T' ||
        little_endian(bytes + 4, 4) != HpetTableBytes) return false;
    const uint32_t block_id = static_cast<uint32_t>(little_endian(bytes + 36, 4));
    const uint8_t address_space = bytes[40];
    const uint8_t register_width = bytes[41];
    const uint8_t register_offset = bytes[42];
    const uint8_t access_size = bytes[43];
    const uint64_t address = little_endian(bytes + 44, 8);
    // HPET has a fixed register layout. QEMU firmware may leave GAS width
    // and access size unspecified (both zero). Accept that observed encoding
    // without inferring register access width from arbitrary GAS values.
    // Explicit width remains restricted to 64 bits.
    const bool valid_width = register_width == 64 ||
                             (register_width == 0 && access_size == 0);
    // Restrict the first implementation to low physical MMIO pages.
    if (address_space != 0 || !valid_width || register_offset != 0 ||
        (access_size != 0 && access_size != 3 && access_size != 4) ||
        !address || (address & 0xfffULL) || address >= 0x100000000ULL)
        return false;
    if (!(block_id & 0xffu) || (block_id & 0xffu) == 0xffu ||
        (block_id & (1u << 14)) || !(block_id >> 16) ||
        (block_id >> 16) == 0xffffu) return false;
    const uint8_t page_protection = bytes[55];
    // Reject reserved protection encodings and reserved flag bits.
    if (page_protection > 2) return false;
    result = {address, block_id, static_cast<uint16_t>(little_endian(bytes + 53, 2)),
              bytes[52], page_protection};
    return true;
}

}
