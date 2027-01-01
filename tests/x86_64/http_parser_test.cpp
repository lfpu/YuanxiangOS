#include "../../apps/http_service/http_parser.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>

using namespace YuanxiangOS::Http;

static void check(const std::string& input, Result expected) {
    Parser parser;
    assert(parser.feed(input.data(), static_cast<uint32_t>(input.size())) == expected);
    Request request{};
    assert(parser.request(request) == (expected == Result::Ok));
    if (expected != Result::Ok) assert(!request.target[0]);
}

int main() {
    const std::string valid = "GET /health HTTP/1.1\r\nHost: yuanxiangos:8080\r\nContent-Length: 0\r\n\r\n";
    for (size_t split = 0; split <= valid.size(); ++split) {
        Parser parser;
        const auto first = parser.feed(valid.data(), static_cast<uint32_t>(split));
        assert(first == (split == valid.size() ? Result::Ok : Result::NeedMore));
        assert(parser.feed(valid.data() + split, static_cast<uint32_t>(valid.size() - split)) == Result::Ok);
        Request request{};
        assert(parser.request(request));
        assert(request.http11 && request.method == Method::Get);
        assert(std::strcmp(request.target, "/health") == 0);
    }
    Parser incremental;
    for (size_t i = 0; i < valid.size(); ++i)
        assert(incremental.feed(valid.data() + i, 1) == (i + 1 == valid.size() ? Result::Ok : Result::NeedMore));
    assert(incremental.feed("x", 1) == Result::BadRequest);
    check("HEAD / HTTP/1.0\r\n\r\n", Result::Ok);
    check("GET / HTTP/1.1\r\nhOsT: yuanxiangos\r\n\r\n", Result::Ok);
    check("GET / HTTP/1.1\r\n\r\n", Result::BadRequest);
    check("GET / HTTP/1.1\r\nHost: \r\n\r\n", Result::BadRequest);
    check("GET / HTTP/1.1\r\nHost: a\r\nHOST: b\r\n\r\n", Result::BadRequest);
    check("GET / HTTP/1.0\r\nHost: a b\r\n\r\n", Result::BadRequest);
    check("GET / HTTP/1.0\n\n", Result::BadRequest);
    check("GET / HTTP/1.0\rX", Result::BadRequest);
    check("GET  / HTTP/1.0\r\n\r\n", Result::BadRequest);
    check("GET http://yuanxiangos/ HTTP/1.0\r\n\r\n", Result::BadRequest);
    check("GET /../secret HTTP/1.0\r\n\r\n", Result::BadRequest);
    check("GET /%2e%2e HTTP/1.0\r\n\r\n", Result::BadRequest);
    check("GET /?x=1 HTTP/1.0\r\n\r\n", Result::BadRequest);
    check("GET / HTTP/1.0\r\n Host: x\r\n\r\n", Result::BadRequest);
    check("GET / HTTP/1.0\r\nHost : x\r\n\r\n", Result::BadRequest);
    check("POST / HTTP/1.0\r\n\r\n", Result::MethodNotAllowed);
    check("GET / HTTP/2.0\r\n\r\n", Result::VersionNotSupported);
    check("GET / HTTP/1.0\r\nTransfer-Encoding: chunked\r\n\r\n", Result::BadRequest);
    check("GET / HTTP/1.0\r\nContent-Length: 1\r\n\r\nx", Result::BadRequest);
    check("GET / HTTP/1.0\r\nContent-Length: 00\r\n\r\n", Result::BadRequest);
    check("GET / HTTP/1.0\r\nContent-Length: 0\r\nContent-Length: 0\r\n\r\n", Result::BadRequest);
    check("GET / HTTP/1.0\r\nExpect: 100-continue\r\n\r\n", Result::BadRequest);
    check("GET / HTTP/1.0\r\nUpgrade: websocket\r\n\r\n", Result::BadRequest);
    check(valid + "GET / HTTP/1.0\r\n\r\n", Result::BadRequest);
    check(std::string("GET / HTTP/1.0\r\nX: ") + '\0' + "\r\n\r\n", Result::BadRequest);
    check("GET /" + std::string(MaxTargetBytes, 'a') + " HTTP/1.0\r\n\r\n", Result::TooLarge);
    check("GET / HTTP/1.0\r\nX: " + std::string(MaxLineBytes, 'a'), Result::TooLarge);
    std::string headers = "GET / HTTP/1.0\r\n";
    for (unsigned i = 0; i <= MaxHeaders; ++i) headers += "X: a\r\n";
    check(headers + "\r\n", Result::TooLarge);
    headers = "GET / HTTP/1.0\r\n";
    for (unsigned i = 0; i < 12; ++i) headers += "X: " + std::string(200, 'a') + "\r\n";
    check(headers + "\r\n", Result::TooLarge);
    check("GET / HTTP/1.1\r\nHost: yuanxiangos\r\n", Result::NeedMore);
    std::puts("PASS: bounded HTTP parser, fragmented input, strict framing, method restrictions, capacity limits and malformed request rejection");
}
