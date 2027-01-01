#include "acpi_tables.h"

namespace YuanxiangOS::Boot::ACPI {
namespace {
constexpr uint64_t Limit = 0x100000000ULL;
uint32_t le32(const uint8_t* p) {
    uint32_t value = 0;
    for (unsigned i = 0; i != 4; ++i) value |= uint32_t(p[i]) << (8u * i);
    return value;
}
uint64_t le64(const uint8_t* p) {
    return uint64_t(le32(p)) | (uint64_t(le32(p + 4)) << 32);
}
bool signature(const char* a, const char* b, unsigned count) {
    for (unsigned i = 0; i != count; ++i) if (a[i] != b[i]) return false;
    return true;
}
bool checksum(const uint8_t* data, uint32_t bytes) {
    uint8_t sum = 0;
    for (uint32_t i = 0; i != bytes; ++i) sum += data[i];
    return sum == 0;
}
bool span(uint64_t address, uint32_t bytes) {
    return address && address < Limit && bytes && bytes <= Limit - address;
}
}

bool validate_table(PhysicalRead read, void* context, uint64_t address, Table& table) {
    table = {};
    uint8_t header[HeaderBytes];
    if (!read || !span(address, sizeof(header)) || !read(context, address, header, sizeof(header))) return false;
    const uint32_t length = le32(header + 4);
    if (length < HeaderBytes || length > MaxTableBytes || !span(address, length)) return false;
    uint8_t chunk[256];
    uint8_t sum = 0;
    for (uint32_t offset = 0; offset < length;) {
        uint32_t count = length - offset;
        if (count > sizeof(chunk)) count = sizeof(chunk);
        if (!read(context, address + offset, chunk, count)) return false;
        for (uint32_t i = 0; i != count; ++i) sum += chunk[i];
        offset += count;
    }
    if (sum) return false;
    table.address = address;
    table.length = length;
    for (unsigned i = 0; i != 4; ++i) table.signature[i] = static_cast<char>(header[i]);
    return true;
}

bool find_root(const uint8_t* rsdp, uint32_t bytes, PhysicalRead read, void* context, Table& root) {
    root = {};
    if (!rsdp || bytes < 20 || !signature(reinterpret_cast<const char*>(rsdp), "RSD PTR ", 8) || !checksum(rsdp, 20)) return false;
    Table candidate = {};
    if (rsdp[15] >= 2) {
        if (bytes < 36) return false;
        const uint32_t length = le32(rsdp + 20);
        if (length < 36 || length > bytes || length > 4096 || !checksum(rsdp, length)) return false;
        const uint64_t xsdt = le64(rsdp + 24);
        if (validate_table(read, context, xsdt, candidate) && signature(candidate.signature, "XSDT", 4) && (candidate.length - HeaderBytes) % 8 == 0 && (candidate.length - HeaderBytes) / 8 <= MaxRootEntries) {
            root = candidate;
            return true;
        }
    }
    if (!validate_table(read, context, le32(rsdp + 16), candidate) || !signature(candidate.signature, "RSDT", 4)) return false;
    if ((candidate.length - HeaderBytes) % 4 || (candidate.length - HeaderBytes) / 4 > MaxRootEntries) return false;
    root = candidate;
    return true;
}

bool find_table(const Table& root, PhysicalRead read, void* context, const char* name, unsigned occurrence, Table& result) {
    result = {};
    if (!read || !name || root.length < HeaderBytes || root.length > MaxTableBytes || !span(root.address, root.length)) return false;
    unsigned width = 0;
    if (signature(root.signature, "XSDT", 4)) width = 8;
    else if (signature(root.signature, "RSDT", 4)) width = 4;
    else return false;
    const uint32_t payload = root.length - HeaderBytes;
    if (payload % width || payload / width > MaxRootEntries) return false;
    for (uint32_t offset = HeaderBytes; offset < root.length; offset += width) {
        uint8_t entry[8] = {};
        if (!read(context, root.address + offset, entry, width)) return false;
        const uint64_t address = width == 8 ? le64(entry) : le32(entry);
        char tag[4];
        if (!span(address, sizeof(tag)) || !read(context, address, tag, sizeof(tag)) || !signature(tag, name, 4)) continue;
        Table candidate = {};
        if (!validate_table(read, context, address, candidate)) continue;
        if (occurrence) { --occurrence; continue; }
        result = candidate;
        return true;
    }
    return false;
}

bool find_dsdt(const Table& fadt, PhysicalRead read, void* context, Table& result) {
    result = {};
    if (!read || !signature(fadt.signature, "FACP", 4) || fadt.length < 44 || fadt.length > MaxTableBytes || !span(fadt.address, fadt.length)) return false;
    uint8_t pointer[8] = {};
    Table candidate = {};
    if (fadt.length >= 148 && read(context, fadt.address + 140, pointer, 8) && validate_table(read, context, le64(pointer), candidate) && signature(candidate.signature, "DSDT", 4)) {
        result = candidate;
        return true;
    }
    if (!read(context, fadt.address + 40, pointer, 4) || !validate_table(read, context, le32(pointer), candidate) || !signature(candidate.signature, "DSDT", 4)) return false;
    result = candidate;
    return true;
}
}
