#include "../../kernel/platform/rtc_access_policy.h"
#include <cassert>
#include <cstdio>

namespace R = YuanxiangOS::Platform::RtcAccess;

int main() {
    const R::Authorization allowed{true,true,true,true,true,0x32,0x80};
    assert(R::permitted(allowed));
    uint8_t selector = 0;
    for (unsigned mask = 0; mask < 32; ++mask) {
        auto auth = allowed;
        auth.firmware_valid = (mask & 1u) != 0;
        auth.legacy_cmos = (mask & 2u) != 0;
        auth.bsp_context = (mask & 4u) != 0;
        auth.exclusive_owner = (mask & 8u) != 0;
        auth.selector_state_known = (mask & 16u) != 0;
        assert(R::permitted(auth) == (mask == 31));
        assert(R::select(auth, 0x32, selector) == (mask == 31));
        assert(selector == (mask == 31 ? 0xb2 : 0));
    }
    for (unsigned nmi = 0; nmi < 2; ++nmi) {
        auto auth = allowed;
        auth.saved_selector = static_cast<uint8_t>(nmi << 7);
        for (unsigned index = 0; index < 256; ++index) {
            const bool valid = index == 0 || index == 2 || index == 4 ||
                index == 7 || index == 8 || index == 9 || index == 10 ||
                index == 11 || index == 13 || index == 0x32;
            assert(R::select(auth, static_cast<uint8_t>(index), selector) == valid);
            assert(selector == (valid ? ((nmi << 7) | index) : 0));
        }
    }
    auto auth = allowed;
    auth.century_register = 0x0c;
    assert(!R::permitted(auth));
    assert(!R::select(auth, 0x0c, selector));
    auth.century_register = 0x80;
    assert(!R::permitted(auth));
    std::puts("PASS: RTC authorization gates, NMI mask preservation and exhaustive register selection");
}
