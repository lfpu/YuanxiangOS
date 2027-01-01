#ifndef YUANXIANGOS_HTTP_BOOT_POLICY_H
#define YUANXIANGOS_HTTP_BOOT_POLICY_H

#include <stdint.h>

namespace YuanxiangOS::Net::HttpPolicy {

constexpr uint16_t Port = 8080;
enum class Mode { Disabled, Enabled, Invalid };

constexpr bool whitespace(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}
constexpr bool equals(const char* begin, const char* end, const char* expected) {
    while (begin != end && *expected && *begin == *expected) {
        ++begin;
        ++expected;
    }
    return begin == end && !*expected;
}
constexpr Mode parse(const char* command_line) {
    if (!command_line) return Mode::Disabled;
    Mode result = Mode::Disabled;
    bool seen = false;
    while (*command_line) {
        while (whitespace(*command_line)) ++command_line;
        const char* begin = command_line;
        while (*command_line && !whitespace(*command_line)) ++command_line;
        const char* end = command_line;
        const char* key = "yuanxiangos.http";
        const char* cursor = begin;
        while (*key && cursor != end && *cursor == *key) {
            ++cursor;
            ++key;
        }
        if (*key || (cursor != end && *cursor != '=')) continue;
        if (seen) return Mode::Invalid;
        seen = true;
        if (equals(begin, end, "yuanxiangos.http=on")) result = Mode::Enabled;
        else if (equals(begin, end, "yuanxiangos.http=off")) result = Mode::Disabled;
        else return Mode::Invalid;
    }
    return result;
}

}
#endif
