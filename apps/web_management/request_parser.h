#ifndef YUANXIANGOS_WEB_REQUEST_PARSER_H
#define YUANXIANGOS_WEB_REQUEST_PARSER_H

#include "request.h"
#include "../http_service/http_parser.h"

namespace YuanxiangOS::Web {

// One HTTP/1.1 request per TLS connection. No pipelining or chunked bodies.
class RequestParser {
public:
    RequestParser() = default;
    RequestParser(const RequestParser&) = delete;
    RequestParser& operator=(const RequestParser&) = delete;
    ~RequestParser() { secure_clear(line_, sizeof(line_)); }

    ParseResult feed(const char* data, size_t size) {
        if (result_ != ParseResult::NeedMore) {
            if (size && result_ == ParseResult::Complete) return fail(ParseResult::BadRequest);
            return result_;
        }
        if (!data && size) return fail(ParseResult::BadRequest);
        for (size_t i = 0; i < size; ++i) {
            if (body_mode_) {
                request_.body[request_.body_size++] = static_cast<uint8_t>(data[i]);
                if (request_.body_size == expected_body_) {
                    if (i + 1 != size) return fail(ParseResult::BadRequest);
                    return result_ = ParseResult::Complete;
                }
                continue;
            }
            if (++total_ > MaxHeaderBytes) return fail(ParseResult::TooLarge);
            const char c = data[i];
            if (cr_) {
                if (c != '\n') return fail(ParseResult::BadRequest);
                cr_ = false;
                const auto parsed = finish_line();
                secure_clear(line_, sizeof(line_));
                used_ = 0;
                if (parsed == ParseResult::Complete) {
                    if (i + 1 != size) return fail(ParseResult::BadRequest);
                    return result_ = parsed;
                }
                if (parsed != ParseResult::NeedMore) return fail(parsed);
                continue;
            }
            if (c == '\r') { cr_ = true; continue; }
            const auto byte = static_cast<unsigned char>(c);
            if ((byte < 32 && c != '\t') || byte >= 127) return fail(ParseResult::BadRequest);
            if (used_ == MaxLineBytes) return fail(ParseResult::TooLarge);
            line_[used_++] = c;
        }
        return result_;
    }

    const Request* request() const {
        return result_ == ParseResult::Complete ? &request_ : nullptr;
    }
    ParseResult result() const { return result_; }

private:
    Request request_{};
    ParseResult result_ = ParseResult::NeedMore;
    char line_[MaxLineBytes]{};
    size_t used_ = 0, total_ = 0, headers_ = 0, expected_body_ = 0;
    bool cr_ = false, started_ = false, body_mode_ = false;
    bool host_ = false, length_ = false, content_type_ = false;

    static bool equal(const char* text, size_t size, const char* expected, bool insensitive = false) {
        return Http::equal(text, static_cast<uint32_t>(size), expected, insensitive);
    }

    ParseResult fail(ParseResult result) {
        request_.clear();
        secure_clear(line_, sizeof(line_));
        used_ = 0;
        return result_ = result;
    }

    ParseResult parse_start();
    ParseResult parse_header();
    ParseResult finish_headers();

    ParseResult finish_line() {
        if (!started_) {
            started_ = true;
            return parse_start();
        }
        return used_ ? parse_header() : finish_headers();
    }
};

}
#endif
