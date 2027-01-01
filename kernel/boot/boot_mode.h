#ifndef YUANXIANGOS_BOOT_MODE_H
#define YUANXIANGOS_BOOT_MODE_H

namespace YuanxiangOS::Boot {

enum class Mode { Desktop, Headless, Invalid };

// Parse complete whitespace-delimited tokens. Unrelated boot options remain
// available to their respective consumers. Duplicate mode options are rejected.
inline Mode parse_mode(const char* text) {
    Mode result = Mode::Desktop;
    bool seen = false;
    if (!text) return result;
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    const auto equals = [](const char* token, unsigned length, const char* expected) {
        unsigned i = 0;
        while (i < length && expected[i] && token[i] == expected[i]) ++i;
        return i == length && expected[i] == 0;
    };
    while (*text) {
        while (space(*text)) ++text;
        if (!*text) break;
        const char* token = text;
        unsigned length = 0;
        while (*text && !space(*text)) { ++text; ++length; }
        constexpr char prefix[] = "yuanxiangos.mode";
        unsigned i = 0;
        while (i < length && prefix[i] && token[i] == prefix[i]) ++i;
        if (prefix[i] || (i < length && token[i] != '=')) continue;
        if (seen) return Mode::Invalid;
        seen = true;
        if (equals(token, length, "yuanxiangos.mode=desktop")) result = Mode::Desktop;
        else if (equals(token, length, "yuanxiangos.mode=headless")) result = Mode::Headless;
        else return Mode::Invalid;
    }
    return result;
}

}
#endif
