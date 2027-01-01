#ifndef YUANXIANGOS_ACPI_POWER_CAPABILITIES_H
#define YUANXIANGOS_ACPI_POWER_CAPABILITIES_H
#include "acpi_tables.h"

namespace YuanxiangOS::Boot::ACPI {
struct PowerCapabilities {
    bool valid=false;
    bool hardware_reduced=false;
    bool low_power_s0_idle=false;
    bool processor_c1=false;
    uint16_t c2_latency_us=0xffffu;
    uint16_t c3_latency_us=0xffffu;
};

// Read validated FADT metadata only. Never access the registers it describes.
inline bool discover_power(const Table& fadt, PhysicalRead read, void* context, PowerCapabilities& out) {
    out={};
    Table verified{};
    if (!validate_table(read,context,fadt.address,verified) || verified.length!=fadt.length ||
        verified.signature[0]!='F' || verified.signature[1]!='A' ||
        verified.signature[2]!='C' || verified.signature[3]!='P' || verified.length<116u) return false;
    uint8_t flags[4]{}, latency[4]{};
    if (!read(context,verified.address+112,flags,4) || !read(context,verified.address+96,latency,4)) return false;
    const uint32_t bits=uint32_t(flags[0]) | (uint32_t(flags[1])<<8) |
        (uint32_t(flags[2])<<16) | (uint32_t(flags[3])<<24);
    out.hardware_reduced=(bits&(1u<<20))!=0;
    out.low_power_s0_idle=(bits&(1u<<21))!=0;
    out.processor_c1=(bits&(1u<<2))!=0;
    out.c2_latency_us=uint16_t(latency[0]) | (uint16_t(latency[1])<<8);
    out.c3_latency_us=uint16_t(latency[2]) | (uint16_t(latency[3])<<8);
    out.valid=true;
    return true;
}
}
#endif
