#include "request_parser.h"

namespace YuanxiangOS::Web {

ParseResult RequestParser::parse_start() {
    if (equal(line_, used_, "GET / HTTP/1.1")) request_.route = Route::Index;
    else if (equal(line_, used_, "GET /api/status HTTP/1.1")) request_.route = Route::Status;
    else if (equal(line_, used_, "POST /api/login HTTP/1.1")) request_.route = Route::Login;
    else if (equal(line_, used_, "POST /api/logout HTTP/1.1")) request_.route = Route::Logout;
    else if (equal(line_, used_, "POST /api/confirm HTTP/1.1")) request_.route = Route::Confirm;
    else return ParseResult::Unsupported;
    return ParseResult::NeedMore;
}

ParseResult RequestParser::finish_headers() {
    if (!host_) return ParseResult::BadRequest;
    switch (request_.route) {
        case Route::Login:
            if (request_.authenticated_header || !length_ || !expected_body_ || !content_type_)
                return ParseResult::BadRequest;
            body_mode_ = true;
            return ParseResult::NeedMore;
        case Route::Status:
        case Route::Logout:
        case Route::Confirm:
            if (!request_.authenticated_header) return ParseResult::BadRequest;
            break;
        case Route::Index:
            if (request_.authenticated_header) return ParseResult::BadRequest;
            break;
        default: return ParseResult::BadRequest;
    }
    if (expected_body_ || content_type_) return ParseResult::BadRequest;
    if ((request_.route == Route::Logout || request_.route == Route::Confirm) && !length_)
        return ParseResult::BadRequest;
    return ParseResult::Complete;
}

}

namespace YuanxiangOS::Web {

ParseResult RequestParser::parse_header() {
    if (++headers_ > MaxHeaders) return ParseResult::TooLarge;
    size_t colon = 0;
    while (colon < used_ && line_[colon] != ':') {
        if (!Http::token(line_[colon])) return ParseResult::BadRequest;
        ++colon;
    }
    if (!colon || colon == used_) return ParseResult::BadRequest;
    size_t begin = colon + 1, end = used_;
    while (begin < end && (line_[begin] == ' ' || line_[begin] == '\t')) ++begin;
    while (end > begin && (line_[end - 1] == ' ' || line_[end - 1] == '\t')) --end;
    const char* value = line_ + begin;
    const size_t size = end - begin;

    if (equal(line_, colon, "transfer-encoding", true) ||
        equal(line_, colon, "expect", true) ||
        equal(line_, colon, "upgrade", true) ||
        equal(line_, colon, "trailer", true) ||
        equal(line_, colon, "content-encoding", true) ||
        equal(line_, colon, "cookie", true) ||
        equal(line_, colon, "proxy-authorization", true))
        return ParseResult::BadRequest;

    if (equal(line_, colon, "host", true)) {
        if (host_ || !size || size > 128) return ParseResult::BadRequest;
        for (size_t i = 0; i < size; ++i) {
            const char c = Http::lower(value[i]);
            if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                  c == '.' || c == '-' || c == ':')) return ParseResult::BadRequest;
        }
        host_ = true;
    } else if (equal(line_, colon, "content-length", true)) {
        if (length_ || !size || (size > 1 && value[0] == '0'))
            return ParseResult::BadRequest;
        size_t length = 0;
        for (size_t i = 0; i < size; ++i) {
            if (value[i] < '0' || value[i] > '9') return ParseResult::BadRequest;
            const size_t digit = static_cast<size_t>(value[i] - '0');
            if (length > (MaxBodyBytes - digit) / 10u) return ParseResult::TooLarge;
            length = length * 10u + digit;
        }
        expected_body_ = length;
        length_ = true;
    } else if (equal(line_, colon, "content-type", true)) {
        if (content_type_ || !equal(value, size, "application/octet-stream", true))
            return ParseResult::BadRequest;
        content_type_ = true;
    } else if (equal(line_, colon, "authorization", true)) {
        if (request_.authenticated_header || !decode_bearer(value, size, request_.token))
            return ParseResult::BadRequest;
        request_.authenticated_header = true;
    }
    return ParseResult::NeedMore;
}

}
