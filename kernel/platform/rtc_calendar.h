#ifndef YUANXIANGOS_PLATFORM_RTC_CALENDAR_H
#define YUANXIANGOS_PLATFORM_RTC_CALENDAR_H

#include "utc_calendar.h"

namespace YuanxiangOS::Platform::RtcCalendar {

struct Snapshot {
    uint8_t second, minute, hour, day, month, year, century;
    uint8_t status_b, status_d;
};

// CMOS format conversion only. Valid register contents do not establish
// that the RTC has been set to UTC or that its time is trustworthy.
constexpr bool decode(const Snapshot& raw, UtcCalendar::DateTime& output) {
    output = {};
    if (!(raw.status_d & 0x80u) || (raw.status_b & 0x80u)) return false;
    const bool binary = (raw.status_b & 4u) != 0;
    const bool mode24 = (raw.status_b & 2u) != 0;
    const bool pm = (raw.hour & 0x80u) != 0;
    uint8_t second = raw.second, minute = raw.minute;
    uint8_t hour = raw.hour & 0x7fu;
    uint8_t day = raw.day, month = raw.month;
    uint8_t year = raw.year, century = raw.century;
    if (mode24 && pm) return false;
    if (!binary) {
        if (!UtcCalendar::decode_bcd(second, second) ||
            !UtcCalendar::decode_bcd(minute, minute) ||
            !UtcCalendar::decode_bcd(hour, hour) ||
            !UtcCalendar::decode_bcd(day, day) ||
            !UtcCalendar::decode_bcd(month, month) ||
            !UtcCalendar::decode_bcd(year, year) ||
            !UtcCalendar::decode_bcd(century, century)) return false;
    }
    if (year > 99 || century < 19 || century > 99) return false;
    if (!mode24) {
        if (hour < 1 || hour > 12) return false;
        hour = static_cast<uint8_t>(hour % 12u + (pm ? 12u : 0u));
    }
    const UtcCalendar::DateTime candidate{
        static_cast<uint32_t>(century) * 100u + year,
        month, day, hour, minute, second};
    uint64_t epoch = 0;
    if (!UtcCalendar::to_epoch(candidate, epoch)) return false;
    output = candidate;
    return true;
}

constexpr bool same(const Snapshot& a, const Snapshot& b) {
    return a.second == b.second && a.minute == b.minute &&
           a.hour == b.hour && a.day == b.day && a.month == b.month &&
           a.year == b.year && a.century == b.century &&
           a.status_b == b.status_b && a.status_d == b.status_d;
}

}
#endif
