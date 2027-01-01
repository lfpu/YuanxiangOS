#include <yuanxiangos/system_brand.h>
#ifndef YUANXIANGOS_HTTP_RESPONSE_H
#define YUANXIANGOS_HTTP_RESPONSE_H

#include "http_parser.h"

namespace YuanxiangOS::Http {

struct Response {
    uint32_t status;
    const char* reason;
    const char* body;
    bool head_only;
};

inline Response route(const Request& request) {
    const bool head = request.method == Method::Head;
    uint32_t length = 0;
    while (length <= MaxTargetBytes && request.target[length]) ++length;
    if (length > MaxTargetBytes) return {400, "Bad Request", "Bad request\n", head};
    if (equal(request.target, length, "/health"))
        return {200, "OK", "ok\n", head};
    if (equal(request.target, length, "/"))
        return {200, "OK", YUANXIANGOS_PRODUCT_NAME " HTTP service\n", head};
    return {404, "Not Found", "Not found\n", head};
}

inline Response error_response(Result result) {
    switch (result) {
        case Result::MethodNotAllowed: return {405, "Method Not Allowed", "Method not allowed\n", false};
        case Result::TooLarge: return {431, "Request Header Fields Too Large", "Request too large\n", false};
        case Result::VersionNotSupported: return {505, "HTTP Version Not Supported", "HTTP version not supported\n", false};
        case Result::NeedMore: return {408, "Request Timeout", "Request timeout\n", false};
        default: return {400, "Bad Request", "Bad request\n", false};
    }
}

constexpr uint32_t ResponseCapacity = 512;

class ResponseBuffer {
public:
    bool append(const char* text) {
        if (!text) return false;
        while (*text) {
            if (used_ == ResponseCapacity) return false;
            bytes_[used_++] = *text++;
        }
        return true;
    }
    bool decimal(uint32_t value) {
        char digits[11]{};
        unsigned count = 0;
        do {
            digits[count++] = static_cast<char>('0' + value % 10u);
            value /= 10u;
        } while (value);
        while (count) {
            if (used_ == ResponseCapacity) return false;
            bytes_[used_++] = digits[--count];
        }
        return true;
    }
    bool build(const Response& response) {
        used_ = 0;
        if (!response.body || !response.reason) return false;
        uint32_t body_size = 0;
        while (body_size < ResponseCapacity && response.body[body_size]) ++body_size;
        if (body_size == ResponseCapacity) return false;
        const bool ok = append("HTTP/1.1 ") && decimal(response.status) && append(" ") &&
            append(response.reason) && append("\r\nContent-Type: text/plain; charset=utf-8\r\n") &&
            append("Connection: close\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n") &&
            (response.status != 405 || append("Allow: GET, HEAD\r\n")) &&
            append("Content-Length: ") && decimal(body_size) && append("\r\n\r\n") &&
            (response.head_only || append(response.body));
        if (!ok) used_ = 0;
        return ok;
    }
    const char* data() const { return bytes_; }
    uint32_t size() const { return used_; }
private:
    char bytes_[ResponseCapacity]{};
    uint32_t used_ = 0;
};

}
#endif
