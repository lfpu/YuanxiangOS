#ifndef YUANXIANGOS_PLATFORM_AP_STARTUP_AUTHORIZATION_H
#define YUANXIANGOS_PLATFORM_AP_STARTUP_AUTHORIZATION_H

namespace YuanxiangOS::Platform::ApStartup {

// Require one complete explicit token. Duplicate and malformed options
// fail closed. This authorizes fixture evaluation, not physical RAM writes.
inline bool fixture_requested(const char* text, bool execute = false, bool timeout_test = false) {
    if (timeout_test && !execute) return false;
    if (!text) return false;
    bool seen = false;
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    constexpr char prefix[] = "yuanxiangos.ap_startup";
    constexpr char prepare_token[] = "yuanxiangos.ap_startup=fixture";
    constexpr char execute_token[] = "yuanxiangos.ap_startup=execute";
    constexpr char timeout_token[] = "yuanxiangos.ap_startup=timeout";
    const char* required = timeout_test ? timeout_token : execute ? execute_token : prepare_token;
    constexpr unsigned required_length = sizeof(prepare_token) - 1;
    static_assert(sizeof(prepare_token) == sizeof(execute_token));
    static_assert(sizeof(prepare_token) == sizeof(timeout_token));
    while (*text) {
        while (space(*text)) ++text;
        if (!*text) break;
        const char* token = text;
        unsigned length = 0;
        while (*text && !space(*text)) { ++text; ++length; }
        unsigned i = 0;
        while (i < length && prefix[i] && token[i] == prefix[i]) ++i;
        if (prefix[i]) continue;
        if (seen) return false;
        seen = true;
        if (length != required_length) return false;
        for (i = 0; i < length; ++i) {
            if (token[i] != required[i]) return false;
        }
    }
    return seen;
}

}
#endif
