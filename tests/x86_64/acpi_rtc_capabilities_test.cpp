#include "../../kernel/boot/acpi_rtc_capabilities.h"
#include <cassert>
#include <cstdio>
#include <cstring>

using namespace YuanxiangOS::Boot::ACPI;
constexpr uint64_t Base = 0x1000;
struct Fixture { uint8_t data[116]{}; bool deny = false; };

bool read(void* context, uint64_t address, void* output, uint32_t size) {
    auto& f = *static_cast<Fixture*>(context);
    if (f.deny || address < Base || address - Base > sizeof(f.data) ||
        size > sizeof(f.data) - (address - Base)) return false;
    std::memcpy(output, f.data + (address - Base), size);
    return true;
}

void checksum(Fixture& f) {
    f.data[9] = 0;
    uint8_t sum = 0;
    for (auto byte : f.data) sum += byte;
    f.data[9] = uint8_t(0u - sum);
}

int main() {
    Fixture f{};
    std::memcpy(f.data, "FACP", 4);
    f.data[4] = 116;
    f.data[8] = 6;
    f.data[108] = 0x32;
    checksum(f);
    Table table{};
    RtcCapabilities rtc{};
    assert(validate_table(read, &f, Base, table));
    assert(discover_rtc(table, read, &f, rtc));
    assert(rtc.valid && rtc.legacy_cmos && rtc.century_register == 0x32);
    for (unsigned selector = 0; selector < 256; ++selector) {
        f.data[108] = static_cast<uint8_t>(selector);
        checksum(f);
        assert(discover_rtc(table, read, &f, rtc));
        assert(rtc.valid && rtc.legacy_cmos);
        assert(rtc.century_register == (selector >= 0x0e && selector <= 0x7f ? selector : 0));
    }
    f.data[108] = 0x32;
    f.data[109] = 0x20;
    checksum(f);
    assert(discover_rtc(table, read, &f, rtc));
    assert(rtc.valid && !rtc.legacy_cmos && rtc.century_register == 0);
    f.data[109] = 0;
    f.data[114] = 0x10;
    checksum(f);
    assert(discover_rtc(table, read, &f, rtc));
    assert(rtc.valid && !rtc.legacy_cmos && rtc.century_register == 0);
    f.data[114] = 0;
    for (unsigned revision = 0; revision < 3; ++revision) {
        f.data[8] = static_cast<uint8_t>(revision);
        checksum(f);
        assert(!discover_rtc(table, read, &f, rtc) && !rtc.valid);
    }
    f.data[8] = 6;
    checksum(f);
    ++f.data[9];
    assert(!discover_rtc(table, read, &f, rtc) && !rtc.valid);
    checksum(f);
    --table.length;
    assert(!discover_rtc(table, read, &f, rtc));
    ++table.length;
    f.deny = true;
    assert(!discover_rtc(table, read, &f, rtc));
    std::puts("PASS: FADT RTC metadata, 256 century selectors, absent CMOS, reduced hardware and invalid firmware rejection");
}
