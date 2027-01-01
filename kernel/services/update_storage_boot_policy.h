#ifndef YUANXIANGOS_UPDATE_STORAGE_BOOT_POLICY_H
#define YUANXIANGOS_UPDATE_STORAGE_BOOT_POLICY_H

#include <stdint.h>

namespace YuanxiangOS::Services::Update::StorageBootPolicy {

enum class Mode : uint8_t { Off, Initialize, Install, Trial, Confirm, Rollback, Verify, Invalid };

constexpr bool whitespace(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}
constexpr bool equals(const char* begin, const char* end, const char* expected) {
    while (begin != end && *expected && *begin == *expected) { ++begin; ++expected; }
    return begin == end && !*expected;
}
constexpr bool prefix(const char* begin, const char* end, const char* expected) {
    while (*expected) {
        if (begin == end || *begin++ != *expected++) return false;
    }
    return true;
}

// No implicit enablement. Legacy block-write or persistent-probe options
// conflict with the dedicated update fixture, regardless of token order.
constexpr Mode parse(const char* text) {
    if (!text) return Mode::Off;
    Mode result = Mode::Off;
    bool seen = false;
    bool conflict = false;
    while (*text) {
        while (whitespace(*text)) ++text;
        const char* begin = text;
        while (*text && !whitespace(*text)) ++text;
        const char* end = text;
        if (prefix(begin, end, "yuanxiangos.block_write") ||
            prefix(begin, end, "yuanxiangos.persistent_probe") ||
            prefix(begin, end, "yuanxiangos.block_probe") ||
            prefix(begin, end, "yuanxiangos.storage_removal")) conflict = true;
        if (!prefix(begin, end, "yuanxiangos.update_storage")) continue;
        if (seen) return Mode::Invalid;
        seen = true;
        if (equals(begin, end, "yuanxiangos.update_storage=initialize")) result = Mode::Initialize;
        else if (equals(begin, end, "yuanxiangos.update_storage=install")) result = Mode::Install;
        else if (equals(begin, end, "yuanxiangos.update_storage=trial")) result = Mode::Trial;
        else if (equals(begin, end, "yuanxiangos.update_storage=confirm")) result = Mode::Confirm;
        else if (equals(begin, end, "yuanxiangos.update_storage=rollback")) result = Mode::Rollback;
        else if (equals(begin, end, "yuanxiangos.update_storage=verify")) result = Mode::Verify;
        else return Mode::Invalid;
    }
    return conflict ? Mode::Invalid : result;
}

constexpr bool permits_write(Mode mode) {
    return mode == Mode::Initialize || mode == Mode::Install ||
           mode == Mode::Trial || mode == Mode::Confirm || mode == Mode::Rollback;
}

}
#endif
