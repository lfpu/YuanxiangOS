#include "acpi_tables.h"

namespace YuanxiangOS::Boot::ACPI {
namespace {
struct Fixture {
    uint8_t data[1024] = {};
};
constexpr uint64_t Base = 0x100000;
constexpr uint32_t Root = 0x40;
constexpr uint32_t Fadt = 0x100;
constexpr uint32_t Dsdt = 0x200;
constexpr uint32_t Ssdt = 0x300;

void put32(uint8_t* p, uint32_t value) {
    for (unsigned i = 0; i != 4; ++i) p[i] = static_cast<uint8_t>(value >> (8u * i));
}
void put64(uint8_t* p, uint64_t value) {
    put32(p, static_cast<uint32_t>(value));
    put32(p + 4, static_cast<uint32_t>(value >> 32));
}
void fix_checksum(uint8_t* p, uint32_t bytes, uint32_t checksum_offset) {
    p[checksum_offset] = 0;
    uint8_t sum = 0;
    for (uint32_t i = 0; i != bytes; ++i) sum += p[i];
    p[checksum_offset] = static_cast<uint8_t>(0u - sum);
}
void header(uint8_t* p, const char* name, uint32_t length) {
    for (uint32_t i = 0; i != length; ++i) p[i] = 0;
    for (unsigned i = 0; i != 4; ++i) p[i] = static_cast<uint8_t>(name[i]);
    put32(p + 4, length);
    p[8] = 2;
    fix_checksum(p, length, 9);
}
bool read(void* context, uint64_t address, void* output, uint32_t bytes) {
    auto& f = *static_cast<Fixture*>(context);
    if (address < Base || address - Base >= sizeof(f.data)) return false;
    const uint32_t offset = static_cast<uint32_t>(address - Base);
    if (bytes > sizeof(f.data) - offset) return false;
    auto* destination = static_cast<uint8_t*>(output);
    for (uint32_t i = 0; i != bytes; ++i) destination[i] = f.data[offset + i];
    return true;
}
void make_rsdp(uint8_t* rsdp) {
    for (unsigned i = 0; i != 36; ++i) rsdp[i] = 0;
    const char name[] = "RSD PTR ";
    for (unsigned i = 0; i != 8; ++i) rsdp[i] = static_cast<uint8_t>(name[i]);
    rsdp[15] = 2;
    put32(rsdp + 20, 36);
    put64(rsdp + 24, Base + Root);
    fix_checksum(rsdp, 20, 8);
    fix_checksum(rsdp, 36, 32);
}
}

bool self_test() {
    Fixture f;
    header(f.data + Root, "XSDT", 52);
    put64(f.data + Root + 36, Base + Fadt);
    put64(f.data + Root + 44, Base + Ssdt);
    fix_checksum(f.data + Root, 52, 9);
    header(f.data + Fadt, "FACP", 148);
    put64(f.data + Fadt + 140, Base + Dsdt);
    fix_checksum(f.data + Fadt, 148, 9);
    header(f.data + Dsdt, "DSDT", 36);
    header(f.data + Ssdt, "SSDT", 36);
    uint8_t rsdp[36];
    make_rsdp(rsdp);
    Table root = {}, table = {}, dsdt = {};
    if (!find_root(rsdp, sizeof(rsdp), read, &f, root) || root.address != Base + Root || root.length != 52) return false;
    if (!find_table(root, read, &f, "FACP", 0, table) || table.address != Base + Fadt) return false;
    if (!find_dsdt(table, read, &f, dsdt) || dsdt.address != Base + Dsdt) return false;
    if (!find_table(root, read, &f, "SSDT", 0, table) || table.address != Base + Ssdt) return false;
    if (find_table(root, read, &f, "SSDT", 1, table)) return false;
    if (find_table(root, read, &f, "APIC", 0, table)) return false;
    rsdp[32] ^= 1;
    if (find_root(rsdp, sizeof(rsdp), read, &f, table)) return false;
    rsdp[32] ^= 1;
    if (find_root(rsdp, 20, read, &f, table)) return false;
    f.data[Ssdt + 9] ^= 1;
    if (find_table(root, read, &f, "SSDT", 0, table)) return false;
    f.data[Ssdt + 9] ^= 1;
    if (validate_table(read, &f, 0xffffffffULL, table)) return false;
    put32(f.data + Ssdt + 4, MaxTableBytes + 1);
    if (validate_table(read, &f, Base + Ssdt, table)) return false;
    header(f.data + Root, "RSDT", 44);
    put32(f.data + Root + 36, Base + Fadt);
    put32(f.data + Root + 40, Base + Dsdt);
    fix_checksum(f.data + Root, 44, 9);
    rsdp[15] = 0;
    put32(rsdp + 16, Base + Root);
    fix_checksum(rsdp, 20, 8);
    if (!find_root(rsdp, 20, read, &f, root) || root.length != 44) return false;
    if (!find_table(root, read, &f, "DSDT", 0, table) || table.address != Base + Dsdt) return false;
    if (!find_table(root, read, &f, "FACP", 0, table)) return false;
    put64(f.data + Fadt + 140, 0);
    put32(f.data + Fadt + 40, Base + Dsdt);
    fix_checksum(f.data + Fadt, 148, 9);
    if (!find_dsdt(table, read, &f, dsdt) || dsdt.address != Base + Dsdt) return false;
    return true;
}
}
