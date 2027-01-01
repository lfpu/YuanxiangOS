#include "acpi_resources.h"

namespace YuanxiangOS::Boot::ACPI {
namespace {
uint32_t le32(const uint8_t* p) {
    uint32_t value = 0;
    for (unsigned i = 0; i != 4; ++i) value |= uint32_t(p[i]) << (8u * i);
    return value;
}
}

bool parse_memory_resource(const uint8_t* data, uint32_t bytes, MemoryResource& result) {
    result = {};
    if (!data || bytes < 2 || bytes > 4096) return false;
    MemoryResource candidate = {};
    bool found = false;
    uint32_t position = 0;
    while (position < bytes) {
        const uint8_t tag = data[position++];
        if (!(tag & 0x80u)) {
            const uint32_t length = tag & 7u;
            if (length > bytes - position) return false;
            if ((tag & 0x78u) == 0x78u) {
                if (length != 1 || position + length != bytes || !found) return false;
                if (data[position]) {
                    uint8_t sum = 0;
                    for (uint32_t i = 0; i != bytes; ++i) sum += data[i];
                    if (sum) return false;
                }
                result = candidate;
                return true;
            }
            position += length;
            continue;
        }
        if (bytes - position < 2) return false;
        const uint32_t length = uint32_t(data[position]) | (uint32_t(data[position + 1]) << 8);
        position += 2;
        if (length > bytes - position) return false;
        // Fixed Memory32 descriptor.
        if (tag == 0x86u) {
            if (found || length != 9) return false;
            const uint8_t* p = data + position;
            const uint64_t base = le32(p + 1);
            const uint64_t size = le32(p + 5);
            if (!base || !size || size > 0x100000000ULL - base) return false;
            candidate = {base, size, (p[0] & 1u) != 0};
            found = true;
        } else if (tag == 0x81u || tag == 0x82u || tag == 0x85u || tag == 0x87u || tag == 0x88u || tag == 0x8au || tag == 0x8bu) {
            // Unsupported address descriptors must not be silently ignored.
            return false;
        }
        position += length;
    }
    return false;
}
}
