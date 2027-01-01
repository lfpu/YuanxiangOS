#include "../../kernel/platform/utc_calendar.h"
#include <cassert>
#include <cstdio>

namespace C = YuanxiangOS::Platform::UtcCalendar;

int main() {
    uint64_t epoch = 0;
    assert(C::to_epoch({1970, 1, 1, 0, 0, 0}, epoch) && epoch == 0);
    assert(C::to_epoch({2000, 1, 1, 0, 0, 0}, epoch) && epoch == 946684800ULL);
    assert(C::to_epoch({2000, 2, 29, 0, 0, 0}, epoch) && epoch == 951782400ULL);
    assert(C::to_epoch({2038, 1, 19, 3, 14, 8}, epoch) && epoch == 2147483648ULL);
    assert(C::to_epoch({2100, 3, 1, 0, 0, 0}, epoch) && epoch == 4107542400ULL);
    assert(C::to_epoch({9999, 12, 31, 23, 59, 59}, epoch) && epoch == 253402300799ULL);
    assert(!C::to_epoch({2100, 2, 29, 0, 0, 0}, epoch) && epoch == 0);
    assert(!C::to_epoch({2026, 4, 31, 0, 0, 0}, epoch));
    assert(!C::to_epoch({2026, 0, 1, 0, 0, 0}, epoch));
    assert(!C::to_epoch({2026, 13, 1, 0, 0, 0}, epoch));
    assert(!C::to_epoch({2026, 1, 0, 0, 0, 0}, epoch));
    assert(!C::to_epoch({2026, 1, 1, 24, 0, 0}, epoch));
    assert(!C::to_epoch({2026, 1, 1, 0, 60, 0}, epoch));
    assert(!C::to_epoch({2026, 1, 1, 0, 0, 60}, epoch));
    assert(!C::to_epoch({1969, 12, 31, 23, 59, 59}, epoch));
    assert(!C::to_epoch({10000, 1, 1, 0, 0, 0}, epoch));
    for (unsigned raw = 0; raw < 256; ++raw) {
        uint8_t decoded = 255;
        const bool valid = (raw >> 4) <= 9 && (raw & 15) <= 9;
        assert(C::decode_bcd(static_cast<uint8_t>(raw), decoded) == valid);
        assert(decoded == (valid ? (raw >> 4) * 10 + (raw & 15) : 0));
    }
    std::puts("PASS: UTC calendar conversion, leap years, 64-bit epoch, invalid dates and exhaustive BCD decoding");
}
