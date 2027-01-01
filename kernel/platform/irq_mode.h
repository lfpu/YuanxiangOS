#ifndef YUANXIANGOS_PLATFORM_IRQ_MODE_H
#define YUANXIANGOS_PLATFORM_IRQ_MODE_H

namespace YuanxiangOS::Platform {

enum class IrqMode { Pic, Apic, Invalid };

inline IrqMode parse_irq_mode(const char* text) {
    if (!text) return IrqMode::Pic;
    IrqMode mode = IrqMode::Pic;
    bool seen = false;
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    const auto equal = [](const char* token, unsigned length, const char* expected) {
        unsigned i = 0;
        while (i < length && expected[i] && token[i] == expected[i]) ++i;
        return i == length && !expected[i];
    };
    while (*text) {
        while (space(*text)) ++text;
        if (!*text) break;
        const char* token = text;
        unsigned length = 0;
        while (*text && !space(*text)) { ++text; ++length; }
        constexpr char prefix[] = "yuanxiangos.irq";
        unsigned i = 0;
        while (i < length && prefix[i] && token[i] == prefix[i]) ++i;
        if (prefix[i] || (i < length && token[i] != '=')) continue;
        if (seen) return IrqMode::Invalid;
        seen = true;
        if (equal(token, length, "yuanxiangos.irq=pic")) mode = IrqMode::Pic;
        else if (equal(token, length, "yuanxiangos.irq=apic")) mode = IrqMode::Apic;
        else return IrqMode::Invalid;
    }
    return mode;
}

}
#endif
