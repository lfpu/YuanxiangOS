#ifndef YUANXIANGOS_PLATFORM_SMP_FIXTURE_AUTHORIZATION_H
#define YUANXIANGOS_PLATFORM_SMP_FIXTURE_AUTHORIZATION_H

namespace YuanxiangOS::Platform::SmpFixture {

inline bool token_space(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

inline bool token_prefix(const char* token, unsigned length, const char* prefix) noexcept {
    unsigned i = 0;
    while (prefix[i]) {
        if (i >= length || token[i] != prefix[i]) return false;
        ++i;
    }
    return true;
}

inline bool token_equal(const char* token, unsigned length, const char* expected) noexcept {
    unsigned i = 0;
    while (expected[i]) {
        if (i >= length || token[i] != expected[i]) return false;
        ++i;
    }
    return i == length;
}

// Both independent tokens are mandatory. Duplicate and malformed options
// fail closed. Existing AP startup modes never authorize concurrent work.
enum class TlbTimeoutMode { Disabled, Enabled, Invalid };

inline TlbTimeoutMode tlb_timeout_mode(const char* text) noexcept {
    if (!text) return TlbTimeoutMode::Disabled;
    bool seen = false;
    while (*text) {
        while (token_space(*text)) ++text;
        if (!*text) break;
        const char* token = text;
        unsigned length = 0;
        while (*text && !token_space(*text)) {
            ++text;
            ++length;
        }
        if (!token_prefix(token, length, "yuanxiangos.smp_tlb_timeout")) continue;
        if (seen || !token_equal(token, length, "yuanxiangos.smp_tlb_timeout=1"))
            return TlbTimeoutMode::Invalid;
        seen = true;
    }
    return seen ? TlbTimeoutMode::Enabled : TlbTimeoutMode::Disabled;
}

inline bool requested(const char* text) noexcept {
    if (!text || tlb_timeout_mode(text) == TlbTimeoutMode::Invalid) return false;
    bool ap_seen = false;
    bool smp_seen = false;
    while (*text) {
        while (token_space(*text)) ++text;
        if (!*text) break;
        const char* token = text;
        unsigned length = 0;
        while (*text && !token_space(*text)) {
            ++text;
            ++length;
        }
        if (token_prefix(token, length, "yuanxiangos.ap_startup")) {
            if (ap_seen) return false;
            if (!token_equal(token, length, "yuanxiangos.ap_startup=smp-sync")) return false;
            ap_seen = true;
        } else if (token_prefix(token, length, "yuanxiangos.smp_acceptance")) {
            if (smp_seen) return false;
            if (!token_equal(token, length, "yuanxiangos.smp_acceptance=1")) return false;
            smp_seen = true;
        }
    }
    return ap_seen && smp_seen;
}

}
#endif
