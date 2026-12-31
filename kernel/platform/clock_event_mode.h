#ifndef GRAPHOS_PLATFORM_CLOCK_EVENT_MODE_H
#define GRAPHOS_PLATFORM_CLOCK_EVENT_MODE_H

namespace GraphOS::Platform::ClockEvent {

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
        constexpr char prefix[] = "graphos.clockevent";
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
static_assert(parse_event_request("graphos.irq=apic graphos.clocksource=hpet") == Request::Pit);
static_assert(parse_event_request("graphos.clockevent=pit") == Request::Pit);
static_assert(parse_event_request("graphos.clockevent=lapic") == Request::LocalApic);
static_assert(parse_event_request("graphos.clockevent=calibrate") == Request::Calibrate);
static_assert(parse_event_request("graphos.irq=apic graphos.clockevent=calibrate graphos.clocksource=hpet") == Request::Calibrate);
static_assert(parse_event_request("\tgraphos.clockevent=lapic\r\n") == Request::LocalApic);
static_assert(parse_event_request("graphos.clockevent") == Request::Invalid);
static_assert(parse_event_request("graphos.clockevent=") == Request::Invalid);
static_assert(parse_event_request("graphos.clockevent=hpet") == Request::Invalid);
static_assert(parse_event_request("graphos.clockevent=LAPIC") == Request::Invalid);
static_assert(parse_event_request("graphos.clockevent=lapicx") == Request::Invalid);
static_assert(parse_event_request("graphos.clockevent=pit graphos.clockevent=lapic") == Request::Invalid);
static_assert(parse_event_request("graphos.clockevent=calibrate graphos.clockevent=calibrate") == Request::Invalid);
static_assert(parse_event_request("graphos.clockevent_extra=lapic") == Request::Pit);
static_assert(parse_event_request("other=graphos.clockevent=lapic") == Request::Pit);

}
#endif
