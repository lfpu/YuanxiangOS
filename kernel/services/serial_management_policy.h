#ifndef YUANXIANGOS_SERIAL_MANAGEMENT_POLICY_H
#define YUANXIANGOS_SERIAL_MANAGEMENT_POLICY_H

namespace YuanxiangOS::Services::SerialPolicy {

enum class Mode { Disabled, Local, Invalid };

constexpr bool whitespace(char c) {
    return c == ' ' || c == '\t';
}

constexpr bool equals(const char* begin, const char* end, const char* expected) {
    while (begin != end && *expected && *begin == *expected) {
        ++begin;
        ++expected;
    }
    return begin == end && !*expected;
}

constexpr bool prefix(const char* begin, const char* end, const char* expected) {
    while (*expected) {
        if (begin == end || *begin++ != *expected++) return false;
    }
    return true;
}

// Explicit opt-in only. Duplicate, unknown or conflicting values fail closed.
constexpr Mode parse(const char* command_line) {
    if (!command_line) return Mode::Disabled;
    Mode result = Mode::Disabled;
    bool seen = false;
    while (*command_line) {
        while (whitespace(*command_line)) ++command_line;
        const char* begin = command_line;
        while (*command_line && !whitespace(*command_line)) ++command_line;
        const char* end = command_line;
        if (!prefix(begin, end, "yuanxiangos.serial_management")) continue;
        if (seen) return Mode::Invalid;
        seen = true;
        if (equals(begin, end, "yuanxiangos.serial_management=local")) result = Mode::Local;
        else if (equals(begin, end, "yuanxiangos.serial_management=off")) result = Mode::Disabled;
        else return Mode::Invalid;
    }
    return result;
}

}
#endif
