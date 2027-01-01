#include "sdio_cis.h"
#include "sdio_bus.h"

namespace YuanxiangOS::Net::SDIO {
namespace {
constexpr uint8_t TupleNull = 0x00;
constexpr uint8_t TupleEnd = 0xff;
constexpr uint8_t TupleManufacturer = 0x20;
constexpr uint32_t MaxScanBytes = 4096;

bool bus_read(void* context, uint32_t address, uint8_t& value) {
    return static_cast<Bus*>(context)->read_byte(0, address, value);
}
}

bool parse_cis(CisRead read, void* context, uint32_t address, Identity& identity) {
    identity = {};
    if (!read || !address || address > AddressLimit) return false;
    const uint32_t start = address;
    while (address <= AddressLimit && address - start < MaxScanBytes) {
        uint8_t code = 0;
        if (!read(context, address++, code)) return false;
        if (code == TupleEnd) return false;
        if (code == TupleNull) continue;
        uint8_t length = 0;
        if (address > AddressLimit || address - start >= MaxScanBytes || !read(context, address++, length)) return false;
        if (length == 0xff || address > AddressLimit || uint32_t(length) > AddressLimit + 1u - address || uint32_t(length) > MaxScanBytes - (address - start)) return false;
        if (code == TupleManufacturer) {
            if (length < 4) return false;
            uint8_t data[4] = {};
            for (unsigned i = 0; i != 4; ++i) if (!read(context, address + i, data[i])) return false;
            const uint16_t vendor = static_cast<uint16_t>(uint16_t(data[0]) | (uint16_t(data[1]) << 8));
            const uint16_t device = static_cast<uint16_t>(uint16_t(data[2]) | (uint16_t(data[3]) << 8));
            if (!vendor || vendor == 0xffffu || !device || device == 0xffffu) return false;
            identity = {vendor, device};
            return true;
        }
        address += length;
    }
    return false;
}

bool identify(Bus& bus, uint8_t function, Identity& identity) {
    identity = {};
    if (!bus.ready() || function > MaxFunction) return false;
    const uint32_t base = uint32_t(function) * 0x100u + 0x09u;
    uint32_t pointer = 0;
    for (unsigned i = 0; i != 3; ++i) {
        uint8_t value = 0;
        if (!bus.read_byte(0, base + i, value)) return false;
        pointer |= uint32_t(value) << (8u * i);
    }
    return parse_cis(bus_read, &bus, pointer, identity);
}
}
