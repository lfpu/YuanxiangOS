#include "../../kernel/platform/rtc_calendar.h"
#include <cassert>
#include <cstdio>

namespace R = YuanxiangOS::Platform::RtcCalendar;
namespace C = YuanxiangOS::Platform::UtcCalendar;

int main() {
    C::DateTime date{};
    uint64_t epoch = 0;
    const R::Snapshot bcd{0x00,0x00,0x00,0x01,0x01,0x00,0x20,0x02,0x80};
    assert(R::decode(bcd, date));
    assert(C::to_epoch(date, epoch) && epoch == 946684800ULL);
    const R::Snapshot binary{0,0,0,1,1,0,20,6,0x80};
    assert(R::decode(binary, date));
    assert(C::to_epoch(date, epoch) && epoch == 946684800ULL);
    auto value = bcd;
    value.status_b = 0;
    value.hour = 0x12;
    assert(R::decode(value, date) && date.hour == 0);
    value.hour = 0x92;
    assert(R::decode(value, date) && date.hour == 12);
    value.hour = 0x81;
    assert(R::decode(value, date) && date.hour == 13);
    value.hour = 0x01;
    assert(R::decode(value, date) && date.hour == 1);
    value.hour = 0;
    assert(!R::decode(value, date) && date.year == 0);
    value = bcd; value.status_d = 0;
    assert(!R::decode(value, date));
    value = bcd; value.status_b |= 0x80;
    assert(!R::decode(value, date));
    value = bcd; value.hour = 0x80;
    assert(!R::decode(value, date));
    value = bcd; value.minute = 0x6a;
    assert(!R::decode(value, date));
    value = bcd; value.century = 0;
    assert(!R::decode(value, date));
    value = binary; value.year = 100;
    assert(!R::decode(value, date));
    value = bcd; value.month = 0x02; value.day = 0x30;
    assert(!R::decode(value, date));
    value = bcd; value.second = 0x01;
    assert(R::same(bcd, bcd) && !R::same(bcd, value));
    std::puts("PASS: RTC BCD/binary formats, 12/24-hour conversion, invalid state rejection and snapshot consistency");
}
