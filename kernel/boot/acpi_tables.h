#ifndef YUANXIANGOS_ACPI_TABLES_H
#define YUANXIANGOS_ACPI_TABLES_H
#include <stdint.h>

namespace YuanxiangOS::Boot::ACPI {
constexpr uint32_t HeaderBytes = 36;
constexpr uint32_t MaxTableBytes = 1024u * 1024u;
constexpr uint32_t MaxRootEntries = 256;

struct Table {
    uint64_t address;
    uint32_t length;
    char signature[5];
};

using PhysicalRead = bool (*)(void*, uint64_t, void*, uint32_t);

bool validate_table(PhysicalRead read, void* context, uint64_t address, Table& table);
bool find_root(const uint8_t* rsdp, uint32_t bytes, PhysicalRead read, void* context, Table& root);
bool find_table(const Table& root, PhysicalRead read, void* context, const char* signature, unsigned occurrence, Table& result);
bool find_dsdt(const Table& fadt, PhysicalRead read, void* context, Table& result);
bool self_test();
}
#endif
