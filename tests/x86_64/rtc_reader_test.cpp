#include "../../kernel/platform/rtc_reader.h"
#include <cassert>
#include <cstdio>

namespace R = YuanxiangOS::Platform::RtcReader;

struct Fixture {
    uint8_t selected = 0x85;
    unsigned writes = 0, reads = 0;
    bool read_failure = false;
    bool restore_failure = false;
    bool write_failure = false;
};

bool write_port(void* context, uint16_t port, uint8_t value) {
    auto& f = *static_cast<Fixture*>(context);
    assert(port == 0x70);
    assert(value & 0x80);
    ++f.writes;
    if (value == 0x85 && f.restore_failure) return false;
    if (value != 0x85 && f.write_failure) return false;
    f.selected = value;
    return true;
}

bool read_port(void* context, uint16_t port, uint8_t& out) {
    auto& f = *static_cast<Fixture*>(context);
    assert(port == 0x71);
    ++f.reads;
    out = 0;
    if (f.read_failure) return false;
    switch (f.selected & 0x7f) {
        case 0: case 2: case 4: case 9: case 10: return true;
        case 7: case 8: out = 1; return true;
        case 11: out = 6; return true;
        case 13: out = 0x80; return true;
        case 0x32: out = 20; return true;
        default: assert(false); return false;
    }
}

int main() {
    Fixture f{};
    R::Transaction tx{{true,true,true,true,true,0x32,0x85},write_port,read_port,&f};
    uint64_t epoch = 0;
    assert(R::sample(tx, epoch) && epoch == 946684800ULL);
    assert(f.selected == 0x85 && f.writes == 23 && f.reads == 22);
    f = {}; f.read_failure = true;
    assert(!R::sample(tx, epoch) && epoch == 0 && f.selected == 0x85);
    f = {}; f.restore_failure = true;
    assert(!R::sample(tx, epoch) && epoch == 0);
    f = {}; f.write_failure = true;
    assert(!R::sample(tx, epoch) && epoch == 0 && f.selected == 0x85);
    assert(f.reads == 0 && f.writes == 9);
    f = {}; tx.authorization.selector_state_known = false;
    assert(!R::sample(tx, epoch) && epoch == 0);
    assert(f.writes == 0 && f.reads == 0);
    std::puts("PASS: RTC transaction, selector restoration, failure isolation and zero I/O without authorization");
}
