#include "sdio_cis.h"
#include "sdio.h"

namespace YuanxiangOS::Net::SDIO {
namespace {
struct Fixture {
    const uint8_t* data;
    uint32_t size;
    uint32_t base;
    uint32_t reads = 0;
};

bool read_fixture(void* context, uint32_t address, uint8_t& value) {
    auto& f = *static_cast<Fixture*>(context);
    ++f.reads;
    if (address < f.base || address > AddressLimit || address - f.base >= f.size) return false;
    value = f.data[address - f.base];
    return true;
}

bool read_null(void* context, uint32_t, uint8_t& value) {
    ++*static_cast<uint32_t*>(context);
    value = 0;
    return true;
}
}

bool cis_self_test() {
    Identity identity = {};
    const uint8_t valid[] = {0x00, 0x15, 0x02, 0x11, 0x22, 0x20, 0x04, 0x4c, 0x02, 0x23, 0xb7, 0xff};
    Fixture normal = {valid, sizeof(valid), 0x1000};
    if (!parse_cis(read_fixture, &normal, normal.base, identity)) return false;
    if (identity.vendor != 0x024c || identity.device != 0xb723) return false;
    const uint8_t missing[] = {0x00, 0x15, 0x01, 0x42, 0xff};
    Fixture absent = {missing, sizeof(missing), 0x1000};
    if (parse_cis(read_fixture, &absent, absent.base, identity)) return false;
    if (identity.vendor || identity.device) return false;
    const uint8_t malformed[] = {0x20, 0x03, 0x4c, 0x02, 0x23};
    Fixture short_tuple = {malformed, sizeof(malformed), 0x1000};
    if (parse_cis(read_fixture, &short_tuple, short_tuple.base, identity)) return false;
    const uint8_t truncated[] = {0x20, 0x04, 0x4c, 0x02};
    Fixture incomplete = {truncated, sizeof(truncated), 0x1000};
    if (parse_cis(read_fixture, &incomplete, incomplete.base, identity)) return false;
    const uint8_t invalid_id[] = {0x20, 0x04, 0xff, 0xff, 0x23, 0xb7};
    Fixture invalid = {invalid_id, sizeof(invalid_id), 0x1000};
    if (parse_cis(read_fixture, &invalid, invalid.base, identity)) return false;
    const uint8_t invalid_length[] = {0x20, 0xff};
    Fixture bad_length = {invalid_length, sizeof(invalid_length), 0x1000};
    if (parse_cis(read_fixture, &bad_length, bad_length.base, identity)) return false;
    Fixture boundary = {valid, sizeof(valid), AddressLimit - 2};
    if (parse_cis(read_fixture, &boundary, boundary.base, identity)) return false;
    if (parse_cis(read_fixture, &normal, 0, identity)) return false;
    if (parse_cis(read_fixture, &normal, AddressLimit + 1u, identity)) return false;
    if (parse_cis(nullptr, nullptr, 0x1000, identity)) return false;
    uint32_t reads = 0;
    if (parse_cis(read_null, &reads, 0x1000, identity) || reads != 4096) return false;
    return true;
}
}
