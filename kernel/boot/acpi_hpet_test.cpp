#include "acpi_hpet.h"

namespace YuanxiangOS::Boot::ACPI {
namespace {
constexpr uint64_t Base = 0x100000;
struct Fixture {
    uint8_t data[56] = {};
    bool readable = true;
};

void put(uint8_t* output, uint64_t value, unsigned count) {
    for (unsigned i = 0; i < count; ++i)
        output[i] = static_cast<uint8_t>(value >> (8u * i));
}

void checksum(Fixture& f) {
    f.data[9] = 0;
    uint8_t sum = 0;
    for (uint8_t byte : f.data) sum += byte;
    f.data[9] = static_cast<uint8_t>(0u - sum);
}

bool read_fixture(void* context, uint64_t address, void* output, uint32_t bytes) {
    auto& f = *static_cast<Fixture*>(context);
    if (!f.readable || address < Base || address - Base >= sizeof(f.data)) return false;
    const uint32_t offset = static_cast<uint32_t>(address - Base);
    if (bytes > sizeof(f.data) - offset) return false;
    auto* destination = static_cast<uint8_t*>(output);
    for (uint32_t i = 0; i < bytes; ++i) destination[i] = f.data[offset + i];
    return true;
}

Fixture valid_fixture() {
    Fixture f;
    f.data[0] = 'H'; f.data[1] = 'P'; f.data[2] = 'E'; f.data[3] = 'T';
    put(f.data + 4, 56, 4);
    f.data[8] = 1;
    put(f.data + 36, 0x8086a201u, 4);
    f.data[40] = 0;
    f.data[41] = 64;
    f.data[42] = 0;
    f.data[43] = 0;
    put(f.data + 44, 0xfed00000ULL, 8);
    f.data[52] = 0;
    put(f.data + 53, 128, 2);
    f.data[55] = 0;
    checksum(f);
    return f;
}

bool rejected(Fixture& f, const Table& table) {
    HpetDescription result = {1, 2, 3, 4, 5};
    return !parse_hpet(read_fixture, &f, table, result) &&
           !result.address && !result.block_id && !result.minimum_tick &&
           !result.sequence && !result.page_protection;
}
}

bool hpet_self_test() {
    const Table table = {Base, 56, {'H','P','E','T',0}};
    Fixture f = valid_fixture();
    HpetDescription result = {};
    if (!parse_hpet(read_fixture, &f, table, result) ||
        result.address != 0xfed00000ULL || result.block_id != 0x8086a201u ||
        result.minimum_tick != 128 || result.sequence || result.page_protection) return false;
    // Actual QEMU UEFI HPET table observed during runtime acceptance:
    // block ID 0x8086a201, GAS width/access zero, base 0xfed00000,
    // sequence zero, minimum tick zero and page protection zero.
    f = valid_fixture();
    f.data[41] = 0;
    f.data[43] = 0;
    put(f.data + 53, 0, 2);
    checksum(f);
    if (!parse_hpet(read_fixture, &f, table, result) ||
        result.address != 0xfed00000ULL || result.block_id != 0x8086a201u ||
        result.minimum_tick || result.sequence || result.page_protection) return false;
    // An unspecified width must not be combined with explicit access sizes.
    constexpr uint8_t unspecified_width_accesses[] = {1, 2, 3, 4, 5};
    for (uint8_t access : unspecified_width_accesses) {
        f = valid_fixture();
        f.data[41] = 0;
        f.data[43] = access;
        checksum(f);
        if (!rejected(f, table)) return false;
    }
    constexpr uint8_t accesses[] = {3, 4};
    for (uint8_t access : accesses) {
        f = valid_fixture();
        f.data[43] = access;
        checksum(f);
        if (!parse_hpet(read_fixture, &f, table, result)) return false;
    }
    struct Mutation { unsigned offset; uint8_t value; };
    constexpr Mutation invalid[] = {
        {0, 'X'}, {4, 55}, {4, 57}, {40, 1}, {41, 32},
        {42, 1}, {43, 1}, {43, 2}, {43, 5}, {44, 1},
        {48, 1}, {36, 0}, {36, 0xff}, {37, 0xe2}, {55, 3}
    };
    for (const auto& mutation : invalid) {
        f = valid_fixture();
        f.data[mutation.offset] = mutation.value;
        checksum(f);
        if (!rejected(f, table)) return false;
    }
    f = valid_fixture();
    f.data[9] ^= 1;
    if (!rejected(f, table)) return false;
    f = valid_fixture();
    put(f.data + 44, 0, 8);
    checksum(f);
    if (!rejected(f, table)) return false;
    f = valid_fixture();
    put(f.data + 38, 0, 2);
    checksum(f);
    if (!rejected(f, table)) return false;
    f = valid_fixture();
    put(f.data + 38, 0xffff, 2);
    checksum(f);
    if (!rejected(f, table)) return false;
    f = valid_fixture();
    f.readable = false;
    if (!rejected(f, table)) return false;
    f = valid_fixture();
    Table invalid_table = table;
    invalid_table.length = 55;
    if (!rejected(f, invalid_table)) return false;
    invalid_table = table;
    invalid_table.address = Base + 1;
    if (!rejected(f, invalid_table)) return false;
    return true;
}
}
