#ifndef YUANXIANGOS_SHELL_ARGUMENTS_H
#define YUANXIANGOS_SHELL_ARGUMENTS_H

#include <stdint.h>

namespace YuanxiangOS::Shell {

constexpr uint32_t CommandLineCapacity = 128;
constexpr uint32_t ArgumentCapacity = 33;

enum class ParseResult : uint8_t {
    Ok, Empty, TooLong, TooManyArguments, InvalidCharacter,
    UnclosedQuote, InvalidEscape, UnsupportedOperator
};

// Pointer-free parsed command. Offsets remain valid when copied between
// trusted buffers. No expansion, substitution or implicit shell execution.
struct Arguments {
    char storage[CommandLineCapacity + 1]{};
    uint16_t offsets[ArgumentCapacity]{};
    uint32_t count = 0;

    const char* at(uint32_t index) const {
        return index < count ? storage + offsets[index] : nullptr;
    }

    ParseResult parse(const char* line) {
        *this = {};
        if (!line) return ParseResult::InvalidCharacter;
        uint32_t length = 0;
        while (length <= CommandLineCapacity && line[length]) ++length;
        if (length > CommandLineCapacity) return ParseResult::TooLong;
        Arguments candidate{};
        uint32_t source = 0, destination = 0;
        while (source < length) {
            while (source < length && line[source] == ' ') ++source;
            if (source == length) break;
            if (candidate.count == ArgumentCapacity) return ParseResult::TooManyArguments;
            candidate.offsets[candidate.count++] = static_cast<uint16_t>(destination);
            char quote = 0;
            while (source < length) {
                char ch = line[source++];
                if (static_cast<unsigned char>(ch) < 32 || static_cast<unsigned char>(ch) > 126)
                    return ParseResult::InvalidCharacter;
                if (!quote && ch == ' ') break;
                if (ch == '\\' && quote != '\'') {
                    if (source == length) return ParseResult::InvalidEscape;
                    ch = line[source++];
                    if (static_cast<unsigned char>(ch) < 32 || static_cast<unsigned char>(ch) > 126)
                        return ParseResult::InvalidCharacter;
                } else if (ch == '\'' || ch == '"') {
                    if (!quote) { quote = ch; continue; }
                    if (quote == ch) { quote = 0; continue; }
                } else if (!quote && (ch == '|' || ch == '<' || ch == '>' || ch == '&' || ch == ';')) {
                    return ParseResult::UnsupportedOperator;
                }
                if (destination >= CommandLineCapacity) return ParseResult::TooLong;
                candidate.storage[destination++] = ch;
            }
            if (quote) return ParseResult::UnclosedQuote;
            candidate.storage[destination++] = 0;
        }
        if (!candidate.count) return ParseResult::Empty;
        if (!candidate.storage[0]) return ParseResult::InvalidCharacter;
        *this = candidate;
        return ParseResult::Ok;
    }
};

}
#endif
