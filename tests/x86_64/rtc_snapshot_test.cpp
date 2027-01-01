#include "../../kernel/platform/rtc_snapshot.h"
#include <cassert>
#include <cstdio>

namespace R = YuanxiangOS::Platform::RtcSnapshot;

struct Fixture {
    unsigned reads = 0;
    unsigned seconds = 0;
    unsigned status_reads = 0;
    bool busy = false;
    bool changing = false;
    bool deny = false;
    bool transition = false;
    bool invalid_battery = false;
};

bool read_register(void* context, uint8_t index, uint8_t& out) {
    auto& f = *static_cast<Fixture*>(context);
    ++f.reads;
    out = 0;
    if (f.deny) return false;
    switch (index) {
        case 0x00: out = f.changing ? uint8_t(++f.seconds % 60) : 0; break;
        case 0x02: case 0x04: case 0x09: break;
        case 0x07: case 0x08: out = 1; break;
        case 0x0a:
            ++f.status_reads;
            out = f.busy || (f.transition && f.status_reads % 2 == 0) ? 0x80 : 0;
            break;
        case 0x0b: out = 6; break;
        case 0x0d: out = f.invalid_battery ? 0 : 0x80; break;
        case 0x32: out = 20; break;
        default: return false;
    }
    return true;
}

int main() {
    Fixture f{};
    uint64_t epoch = 0;
    assert(R::read_epoch(read_register, &f, 0x32, epoch));
    assert(epoch == 946684800ULL && f.reads == 22);
    f = {}; f.busy = true;
    assert(!R::read_epoch(read_register, &f, 0x32, epoch));
    assert(epoch == 0 && f.reads == R::MaxAttempts);
    f = {}; f.changing = true;
    assert(!R::read_epoch(read_register, &f, 0x32, epoch));
    assert(epoch == 0 && f.reads == R::MaxAttempts * 22);
    f = {}; f.transition = true;
    assert(!R::read_epoch(read_register, &f, 0x32, epoch));
    assert(epoch == 0 && f.reads == R::MaxAttempts * 11);
    f = {}; f.deny = true;
    assert(!R::read_epoch(read_register, &f, 0x32, epoch));
    assert(epoch == 0 && f.reads == R::MaxAttempts);
    f = {}; f.invalid_battery = true;
    assert(!R::read_epoch(read_register, &f, 0x32, epoch) && epoch == 0);
    f = {};
    assert(!R::read_epoch(read_register, &f, 0, epoch) && f.reads == 0);
    assert(!R::read_epoch(nullptr, &f, 0x32, epoch) && f.reads == 0);
    std::puts("PASS: RTC stable snapshots, bounded UIP retries, changing samples, read failure and invalid hardware state");
}
