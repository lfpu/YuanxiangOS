#ifndef YUANXIANGOS_PLATFORM_CLOCK_EVENT_MODE_H
#define YUANXIANGOS_PLATFORM_CLOCK_EVENT_MODE_H

namespace YuanxiangOS::Platform::ClockEvent {

enum class Request { Pit, LocalApic, Calibrate, Invalid };

constexpr bool event_whitespace(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

constexpr bool event_token_equals(const char* begin, const char* end, const char* expected) {
    while (begin != end && *expected && *begin == *expected) {
        ++begin;
        ++expected;
    }
    return begin == end && !*expected;
}

constexpr Request parse_event_request(const char* line) {
    if (!line) return Request::Pit;
    Request result = Request::Pit;
    bool seen = false;
    while (*line) {
        while (event_whitespace(*line)) ++line;
        if (!*line) break;
        const char* begin = line;
        while (*line && !event_whitespace(*line)) ++line;
        const char* end = line;
        constexpr char prefix[] = "yuanxiangos.clockevent";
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
        if (event_token_equals(current, end, "pit")) result = Request::Pit;
        else if (event_token_equals(current, end, "lapic")) result = Request::LocalApic;
        else if (event_token_equals(current, end, "calibrate")) result = Request::Calibrate;
        else return Request::Invalid;
    }
    return result;
}

static_assert(parse_event_request(nullptr) == Request::Pit);
static_assert(parse_event_request("") == Request::Pit);
static_assert(parse_event_request(" \t\r\n") == Request::Pit);
static_assert(parse_event_request("yuanxiangos.irq=apic yuanxiangos.clocksource=hpet") == Request::Pit);
static_assert(parse_event_request("yuanxiangos.clockevent=pit") == Request::Pit);
static_assert(parse_event_request("yuanxiangos.clockevent=lapic") == Request::LocalApic);
static_assert(parse_event_request("yuanxiangos.clockevent=calibrate") == Request::Calibrate);
static_assert(parse_event_request("yuanxiangos.irq=apic yuanxiangos.clockevent=calibrate yuanxiangos.clocksource=hpet") == Request::Calibrate);
static_assert(parse_event_request("\tyuanxiangos.clockevent=lapic\r\n") == Request::LocalApic);
static_assert(parse_event_request("yuanxiangos.clockevent") == Request::Invalid);
static_assert(parse_event_request("yuanxiangos.clockevent=") == Request::Invalid);
static_assert(parse_event_request("yuanxiangos.clockevent=hpet") == Request::Invalid);
static_assert(parse_event_request("yuanxiangos.clockevent=LAPIC") == Request::Invalid);
static_assert(parse_event_request("yuanxiangos.clockevent=lapicx") == Request::Invalid);
static_assert(parse_event_request("yuanxiangos.clockevent=pit yuanxiangos.clockevent=lapic") == Request::Invalid);
static_assert(parse_event_request("yuanxiangos.clockevent=calibrate yuanxiangos.clockevent=calibrate") == Request::Invalid);
static_assert(parse_event_request("yuanxiangos.clockevent_extra=lapic") == Request::Pit);
static_assert(parse_event_request("other=yuanxiangos.clockevent=lapic") == Request::Pit);

}
#endif
