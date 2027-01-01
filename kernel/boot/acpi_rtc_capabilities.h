#ifndef YUANXIANGOS_ACPI_RTC_CAPABILITIES_H
#define YUANXIANGOS_ACPI_RTC_CAPABILITIES_H
#include "acpi_tables.h"

namespace YuanxiangOS::Boot::ACPI {

struct RtcCapabilities {
    bool valid = false;
    bool legacy_cmos = false;
    uint8_t century_register = 0;
};

// Discover firmware metadata only; this does not authorize CMOS access
// or establish that the hardware clock contains trustworthy UTC.
inline bool discover_rtc(const Table& fadt, PhysicalRead read, void* context,
                         RtcCapabilities& out) {
    out = {};
    Table verified{};
    if (!validate_table(read, context, fadt.address, verified) ||
        verified.length != fadt.length || verified.length < 116u ||
        verified.signature[0] != 'F' || verified.signature[1] != 'A' ||
        verified.signature[2] != 'C' || verified.signature[3] != 'P') return false;
    uint8_t revision = 0;
    if (!read(context, verified.address + 8u, &revision, 1) || revision < 3u) return false;
    uint8_t century = 0;
    uint8_t boot_arch[2]{};
    uint8_t flags[4]{};
    if (!read(context, verified.address + 108u, &century, 1) ||
        !read(context, verified.address + 109u, boot_arch, 2) ||
        !read(context, verified.address + 112u, flags, 4)) return false;
    const uint16_t architecture = uint16_t(boot_arch[0]) | (uint16_t(boot_arch[1]) << 8);
    const bool hardware_reduced = (flags[2] & 0x10u) != 0;
    const bool cmos_absent = (architecture & (1u << 5)) != 0;
    out.valid = true;
    out.legacy_cmos = !hardware_reduced && !cmos_absent;
    // Reject standard RTC control/status registers and invalid selectors.
    // A zero century field means firmware did not supply a register.
    if (out.legacy_cmos && century >= 0x0eu && century <= 0x7fu)
        out.century_register = century;
    return true;
}

}
#endif
