#ifndef YUANXIANGOS_PLATFORM_RTC_SNAPSHOT_H
#define YUANXIANGOS_PLATFORM_RTC_SNAPSHOT_H

#include "rtc_calendar.h"

namespace YuanxiangOS::Platform::RtcSnapshot {

constexpr unsigned MaxAttempts = 8;
using RegisterRead = bool (*)(void*, uint8_t, uint8_t&);

// The caller owns CMOS serialization and hardware access authorization.
// Never wait indefinitely for the RTC update-in-progress flag to clear.
inline bool capture(RegisterRead read, void* context, uint8_t century,
                    RtcCalendar::Snapshot& output) {
    output = {};
    if (!read || century < 0x0e || century > 0x7f) return false;
    uint8_t before = 0, after = 0;
    RtcCalendar::Snapshot candidate{};
    if (!read(context, 0x0a, before) || (before & 0x80u)) return false;
    if (!read(context, 0x0b, candidate.status_b) ||
        !read(context, 0x0d, candidate.status_d) ||
        !read(context, 0x00, candidate.second) ||
        !read(context, 0x02, candidate.minute) ||
        !read(context, 0x04, candidate.hour) ||
        !read(context, 0x07, candidate.day) ||
        !read(context, 0x08, candidate.month) ||
        !read(context, 0x09, candidate.year) ||
        !read(context, century, candidate.century) ||
        !read(context, 0x0a, after) || (after & 0x80u)) return false;
    output = candidate;
    return true;
}

inline bool read_epoch(RegisterRead read, void* context, uint8_t century,
                       uint64_t& output) {
    output = 0;
    for (unsigned attempt = 0; attempt < MaxAttempts; ++attempt) {
        RtcCalendar::Snapshot first{}, second{};
        if (!capture(read, context, century, first) ||
            !capture(read, context, century, second) ||
            !RtcCalendar::same(first, second)) continue;
        UtcCalendar::DateTime date{};
        if (!RtcCalendar::decode(second, date)) return false;
        return UtcCalendar::to_epoch(date, output);
    }
    return false;
}

}
#endif
