#ifndef YUANXIANGOS_ACPI_HPET_H
#define YUANXIANGOS_ACPI_HPET_H
#include "acpi_tables.h"

namespace YuanxiangOS::Boot::ACPI {

struct HpetDescription {
    uint64_t address;
    uint32_t block_id;
    uint16_t minimum_tick;
    uint8_t sequence;
    uint8_t page_protection;
};

// Parse a validated ACPI HPET table. No MMIO access or hardware writes.
// The initial backend supports only aligned System Memory register blocks.
bool parse_hpet(PhysicalRead read, void* context, const Table& table, HpetDescription& result);
bool hpet_self_test();

}
#endif
