#ifndef YUANXIANGOS_WEB_REQUEST_H
#define YUANXIANGOS_WEB_REQUEST_H

#include <stdint.h>
#include <stddef.h>
#include "credential.h"
#include "session_table.h"

namespace YuanxiangOS::Web {

constexpr size_t MaxHeaderBytes = 2048;
constexpr size_t MaxLineBytes = 256;
constexpr size_t MaxHeaders = 24;
constexpr size_t MaxBodyBytes = Credential::MaxPasswordBytes;

enum class Route : uint8_t {
    Invalid, Index, Login, Logout, Status, Confirm
};

enum class ParseResult : uint8_t {
    NeedMore, Complete, BadRequest, TooLarge, Unsupported
};

// Restricted management API. Initially read-only after authentication.
// Credentials and tokens are never accepted in URLs or query strings.
// No service-control route until supervisor authorization is implemented.
struct Request {
    Route route = Route::Invalid;
    bool authenticated_header = false;
    SessionTable::Token token{};
    size_t body_size = 0;
    uint8_t body[MaxBodyBytes]{};

    void clear() {
        secure_clear(&token, sizeof(token));
        secure_clear(body, sizeof(body));
        route = Route::Invalid;
        authenticated_header = false;
        body_size = 0;
    }

    Request() = default;
    Request(const Request&) = delete;
    Request& operator=(const Request&) = delete;
    ~Request() { clear(); }
};

inline int hex_digit(char value) {
    if (value >= '0' && value <= '9') return value - '0';
    if (value >= 'a' && value <= 'f') return value - 'a' + 10;
    if (value >= 'A' && value <= 'F') return value - 'A' + 10;
    return -1;
}

inline bool decode_bearer(const char* text, size_t size, SessionTable::Token& output) {
    secure_clear(&output, sizeof(output));
    if (!text || size != 7 + SessionTable::TokenBytes * 2) return false;
    constexpr char prefix[] = "Bearer ";
    for (size_t i = 0; i < 7; ++i)
        if (text[i] != prefix[i]) return false;
    for (size_t i = 0; i < SessionTable::TokenBytes; ++i) {
        const int high = hex_digit(text[7 + 2 * i]);
        const int low = hex_digit(text[8 + 2 * i]);
        if (high < 0 || low < 0) {
            secure_clear(&output, sizeof(output));
            return false;
        }
        output.bytes[i] = static_cast<uint8_t>((high << 4) | low);
    }
    return nonzero(output.bytes, sizeof(output.bytes));
}

}
#endif
