#ifndef GRAPHOS_ACPI_RESOURCES_H
#define GRAPHOS_ACPI_RESOURCES_H
#include <stdint.h>

namespace GraphOS::Boot::ACPI {
struct MemoryResource {
    uint64_t base;
    uint64_t length;
    bool writable;
};

// Parse an already evaluated ACPI resource template. This is not an AML interpreter.
// Reject ambiguous templates containing multiple memory resources.
bool parse_memory_resource(const uint8_t* data, uint32_t bytes, MemoryResource& result);
bool resource_self_test();
}
#endif
