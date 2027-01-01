#ifndef YUANXIANGOS_PLATFORM_CLOCK_SOURCE_MODE_H
#define YUANXIANGOS_PLATFORM_CLOCK_SOURCE_MODE_H

namespace YuanxiangOS::Platform::ClockSource {

enum class Request { Pit, Hpet, Invalid };

constexpr bool whitespace(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

constexpr bool token_equals(const char* begin, const char* end, const char* expected) {
    while (begin != end && *expected && *begin == *expected) {
        ++begin;
        ++expected;
    }
    return begin == end && !*expected;
}

constexpr Request parse_request(const char* command_line) {
    if (!command_line) return Request::Pit;
    Request result = Request::Pit;
    bool seen = false;
    while (*command_line) {
        while (whitespace(*command_line)) ++command_line;
        const char* begin = command_line;
        while (*command_line && !whitespace(*command_line)) ++command_line;
        const char* end = command_line;
        constexpr char prefix[] = "yuanxiangos.clocksource";
        const char* current = begin;
        unsigned index = 0;
        while (current != end && prefix[index] && *current == prefix[index]) {
            ++current;
            ++index;
        }
        if (prefix[index] || (current != end && *current != '=')) continue;
        if (seen || current == end) return Request::Invalid;
        seen = true;
        ++current;
        if (token_equals(current, end, "pit")) result = Request::Pit;
        else if (token_equals(current, end, "hpet")) result = Request::Hpet;
        else return Request::Invalid;
    }
    return result;
}

static_assert(parse_request(nullptr) == Request::Pit);
static_assert(parse_request("") == Request::Pit);
static_assert(parse_request("  \t  ") == Request::Pit);
static_assert(parse_request("yuanxiangos.mode=headless") == Request::Pit);
static_assert(parse_request("yuanxiangos.clocksource=pit") == Request::Pit);
static_assert(parse_request("yuanxiangos.clocksource=hpet") == Request::Hpet);
static_assert(parse_request("yuanxiangos.mode=headless yuanxiangos.clocksource=hpet yuanxiangos.irq=apic") == Request::Hpet);
static_assert(parse_request("\tyuanxiangos.clocksource=hpet\r\n") == Request::Hpet);
static_assert(parse_request("yuanxiangos.clocksource=") == Request::Invalid);
static_assert(parse_request("yuanxiangos.clocksource") == Request::Invalid);
static_assert(parse_request("yuanxiangos.clocksource=tsc") == Request::Invalid);
static_assert(parse_request("yuanxiangos.clocksource=HPET") == Request::Invalid);
static_assert(parse_request("yuanxiangos.clocksource=hpetx") == Request::Invalid);
static_assert(parse_request("yuanxiangos.clocksource=hpet yuanxiangos.clocksource=pit") == Request::Invalid);
static_assert(parse_request("yuanxiangos.clocksource=hpet yuanxiangos.clocksource=hpet") == Request::Invalid);
static_assert(parse_request("yuanxiangos.clocksource_extra=hpet") == Request::Pit);
static_assert(parse_request("other=yuanxiangos.clocksource=hpet") == Request::Pit);

}
#endif
