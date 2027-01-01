#ifndef YUANXIANGOS_HTTP_PARSER_H
#define YUANXIANGOS_HTTP_PARSER_H

#include <stdint.h>

namespace YuanxiangOS::Http {

constexpr uint32_t MaxHeaderBytes = 2048;
constexpr uint32_t MaxLineBytes = 256;
constexpr uint32_t MaxHeaders = 24;
constexpr uint32_t MaxTargetBytes = 128;

enum class Result { NeedMore, Ok, BadRequest, MethodNotAllowed, TooLarge, VersionNotSupported };
enum class Method { Get, Head };
struct Request {
    Method method = Method::Get;
    char target[MaxTargetBytes + 1]{};
    bool http11 = false;
};

inline char lower(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
}
inline bool equal(const char* text, uint32_t size, const char* expected, bool insensitive = false) {
    uint32_t i = 0;
    for (; i < size && expected[i]; ++i)
        if ((insensitive ? lower(text[i]) : text[i]) != expected[i]) return false;
    return i == size && !expected[i];
}
inline bool token(char c) {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return true;
    for (const char* p = "!#$%&'*+-.^_`|~"; *p; ++p) if (c == *p) return true;
    return false;
}

// Deliberately restricted HTTP/1.0 and HTTP/1.1 subset.
// One read-only request per connection. No body, transfer coding,
// pipelining, absolute URI, folded header or ambiguous framing support.
class Parser {
public:
    Result feed(const char* data, uint32_t size) {
        if (result_ != Result::NeedMore) {
            if (size && result_ == Result::Ok) return fail(Result::BadRequest);
            return result_;
        }
        if (!data && size) return fail(Result::BadRequest);
        for (uint32_t i = 0; i < size; ++i) {
            const char c = data[i];
            if (++total_ > MaxHeaderBytes) return fail(Result::TooLarge);
            if (cr_) {
                if (c != '\n') return fail(Result::BadRequest);
                cr_ = false;
                const Result line = finish_line();
                used_ = 0;
                if (line != Result::NeedMore) {
                    if (line == Result::Ok && i + 1u != size) return fail(Result::BadRequest);
                    result_ = line;
                    if (line != Result::Ok) request_ = {};
                    return result_;
                }
                continue;
            }
            if (c == '\r') { cr_ = true; continue; }
            const auto byte = static_cast<unsigned char>(c);
            if ((byte < 32u && c != '\t') || byte >= 127u) return fail(Result::BadRequest);
            if (used_ == MaxLineBytes) return fail(Result::TooLarge);
            line_[used_++] = c;
        }
        return result_;
    }
    Result result() const { return result_; }
    bool request(Request& output) const {
        output = {};
        if (result_ != Result::Ok) return false;
        output = request_;
        return true;
    }
private:
    Result result_ = Result::NeedMore;
    Request request_{};
    char line_[MaxLineBytes]{};
    uint32_t used_ = 0, total_ = 0, headers_ = 0;
    bool cr_ = false, started_ = false, host_ = false, length_ = false;

    Result fail(Result result) {
        request_ = {};
        result_ = result;
        return result;
    }
    Result finish_line() {
        if (!started_) {
            started_ = true;
            uint32_t first = 0;
            while (first < used_ && line_[first] != ' ') ++first;
            if (!first || first == used_) return Result::BadRequest;
            for (uint32_t i = 0; i < first; ++i) if (!token(line_[i])) return Result::BadRequest;
            uint32_t second = first + 1;
            while (second < used_ && line_[second] != ' ') ++second;
            if (second == first + 1 || second == used_) return Result::BadRequest;
            const uint32_t target_size = second - first - 1;
            if (target_size > MaxTargetBytes) return Result::TooLarge;
            if (line_[first + 1] != '/') return Result::BadRequest;
            for (uint32_t i = 0; i < target_size; ++i) {
                const char c = line_[first + 1 + i];
                // No decoding, query parameters, fragments or path traversal syntax.
                if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                      (c >= '0' && c <= '9') || c == '/' || c == '-' || c == '_'))
                    return Result::BadRequest;
                request_.target[i] = c;
            }
            const char* version = line_ + second + 1;
            const uint32_t version_size = used_ - second - 1;
            if (equal(version, version_size, "HTTP/1.1")) request_.http11 = true;
            else if (!equal(version, version_size, "HTTP/1.0")) return Result::VersionNotSupported;
            if (equal(line_, first, "GET")) request_.method = Method::Get;
            else if (equal(line_, first, "HEAD")) request_.method = Method::Head;
            else return Result::MethodNotAllowed;
            return Result::NeedMore;
        }
        if (!used_) return request_.http11 && !host_ ? Result::BadRequest : Result::Ok;
        if (++headers_ > MaxHeaders) return Result::TooLarge;
        uint32_t colon = 0;
        while (colon < used_ && line_[colon] != ':') {
            if (!token(line_[colon])) return Result::BadRequest;
            ++colon;
        }
        if (!colon || colon == used_) return Result::BadRequest;
        uint32_t begin = colon + 1, end = used_;
        while (begin < end && (line_[begin] == ' ' || line_[begin] == '\t')) ++begin;
        while (end > begin && (line_[end - 1] == ' ' || line_[end - 1] == '\t')) --end;
        if (equal(line_, colon, "transfer-encoding", true) ||
            equal(line_, colon, "expect", true) ||
            equal(line_, colon, "upgrade", true)) return Result::BadRequest;
        if (equal(line_, colon, "content-length", true)) {
            if (length_ || end - begin != 1 || line_[begin] != '0') return Result::BadRequest;
            length_ = true;
        }
        if (equal(line_, colon, "host", true)) {
            if (host_ || begin == end) return Result::BadRequest;
            for (uint32_t i = begin; i < end; ++i) {
                const char c = lower(line_[i]);
                if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == ':'))
                    return Result::BadRequest;
            }
            host_ = true;
        }
        return Result::NeedMore;
    }
};

}
#endif
