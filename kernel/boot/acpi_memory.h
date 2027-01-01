#ifndef YUANXIANGOS_ACPI_MEMORY_H
#define YUANXIANGOS_ACPI_MEMORY_H
#include "../multiboot.h"

namespace YuanxiangOS::Boot::ACPI {
// Only firmware-declared ACPI reclaimable and NVS memory is permitted.
bool firmware_span(const MultibootInfo& info, uint64_t address, uint32_t bytes);
bool read_firmware(void* context, uint64_t address, void* output, uint32_t bytes);
bool memory_self_test();
}
#endif
