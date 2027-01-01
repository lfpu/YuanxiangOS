#ifndef YUANXIANGOS_SSH_MANAGEMENT_POLICY_H
#define YUANXIANGOS_SSH_MANAGEMENT_POLICY_H

namespace YuanxiangOS::Net::SSHManagementPolicy {

enum class Mode { Restricted, Inspect, Manage, Invalid };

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

// Boot-owner authorization only. Missing, duplicate or invalid options
// never enable remote management. No remote command can change this policy.
constexpr Mode parse(const char* text) {
    if (!text) return Mode::Restricted;
    Mode result = Mode::Restricted;
    bool seen = false;
    while (*text) {
        while (whitespace(*text)) ++text;
        const char* begin = text;
        while (*text && !whitespace(*text)) ++text;
        const char* end = text;
        const char* key = "yuanxiangos.ssh.management";
        const char* cursor = begin;
        while (*key && cursor != end && *cursor == *key) {
            ++cursor;
            ++key;
        }
        if (*key || (cursor != end && *cursor != '=')) continue;
        if (seen) return Mode::Invalid;
        seen = true;
        if (equals(begin, end, "yuanxiangos.ssh.management=off")) result = Mode::Restricted;
        else if (equals(begin, end, "yuanxiangos.ssh.management=inspect")) result = Mode::Inspect;
        else if (equals(begin, end, "yuanxiangos.ssh.management=on")) result = Mode::Manage;
        else return Mode::Invalid;
    }
    return result;
}

constexpr bool inspect_allowed(Mode mode) {
    return mode == Mode::Inspect || mode == Mode::Manage;
}

constexpr bool control_allowed(Mode mode) {
    return mode == Mode::Manage;
}

static_assert(parse(nullptr) == Mode::Restricted);
static_assert(parse("yuanxiangos.mode=headless yuanxiangos.ssh.management=on") == Mode::Manage);
static_assert(parse("yuanxiangos.ssh.management=inspect") == Mode::Inspect);
static_assert(parse("yuanxiangos.ssh.management=on yuanxiangos.ssh.management=off") == Mode::Invalid);
static_assert(parse("yuanxiangos.ssh.management=invalid") == Mode::Invalid);
static_assert(parse("yuanxiangos.ssh.management") == Mode::Invalid);
static_assert(parse("yuanxiangos.ssh.management.extra=on") == Mode::Restricted);
static_assert(!inspect_allowed(Mode::Invalid) && !control_allowed(Mode::Invalid));

}
#endif
