#ifndef YUANXIANGOS_PLATFORM_UTC_CALENDAR_H
#define YUANXIANGOS_PLATFORM_UTC_CALENDAR_H

#include <stdint.h>

namespace YuanxiangOS::Platform::UtcCalendar {

struct DateTime {
    uint32_t year;
    uint8_t month, day, hour, minute, second;
};

constexpr bool leap(uint32_t year) {
    return year % 4u == 0 && (year % 100u != 0 || year % 400u == 0);
}

constexpr uint8_t month_days(uint32_t year, uint8_t month) {
    if (month < 1 || month > 12) return 0;
    if (month == 2) return leap(year) ? 29 : 28;
    return month == 4 || month == 6 || month == 9 || month == 11 ? 30 : 31;
}

// This converts calendar values only. It does not establish clock trust.
constexpr bool to_epoch(const DateTime& value, uint64_t& output) {
    output = 0;
    if (value.year < 1970 || value.year > 9999 || value.day == 0 ||
        value.day > month_days(value.year, value.month) ||
        value.hour > 23 || value.minute > 59 || value.second > 59) return false;
    uint64_t days = 0;
    for (uint32_t year = 1970; year < value.year; ++year)
        days += leap(year) ? 366u : 365u;
    for (uint8_t month = 1; month < value.month; ++month)
        days += month_days(value.year, month);
    days += value.day - 1u;
    output = days * 86400ULL + value.hour * 3600ULL +
             value.minute * 60ULL + value.second;
    return true;
}

constexpr bool decode_bcd(uint8_t raw, uint8_t& output) {
    output = 0;
    if ((raw & 15u) > 9u || (raw >> 4u) > 9u) return false;
    output = static_cast<uint8_t>((raw >> 4u) * 10u + (raw & 15u));
    return true;
}

}
#endif
