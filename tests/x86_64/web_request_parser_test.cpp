#include <assert.h>
#include <stdio.h>
#include <string>
#include "../../apps/web_management/request_parser.h"

using namespace YuanxiangOS::Web;
using Result = ParseResult;

static const std::string bearer = "Authorization: Bearer " + std::string(64, 'a') + "\r\n";
static const std::string host = "Host: yuanxiangos-test.invalid\r\n";
static const std::string login = "POST /api/login HTTP/1.1\r\n";
static const std::string status = "GET /api/status HTTP/1.1\r\n";
static const std::string type = "Content-Type: application/octet-stream\r\n";

static void expect(const std::string& input, Result expected) {
    RequestParser parser;
    assert(parser.feed(input.data(), input.size()) == expected);
    assert((parser.request() != nullptr) == (expected == Result::Complete));
}

int main() {
    expect("GET / HTTP/1.1\r\n" + host + "\r\n", Result::Complete);
    expect(status + host + bearer + "\r\n", Result::Complete);
    expect("POST /api/logout HTTP/1.1\r\n" + host + bearer + "Content-Length: 0\r\n\r\n", Result::Complete);
    puts("[PASS] Supported routes and methods");

    const std::string body("a\0b", 3);
    const auto request = login + host + type + "Content-Length: 3\r\n\r\n" + body;
    for (size_t split = 0; split <= request.size(); ++split) {
        RequestParser parser;
        const auto first = parser.feed(request.data(), split);
        assert(first == (split == request.size() ? Result::Complete : Result::NeedMore));
        assert(parser.feed(request.data() + split, request.size() - split) == Result::Complete);
        const auto* parsed = parser.request();
        assert(parsed && parsed->route == Route::Login && parsed->body_size == 3);
        assert(parsed->body[0] == 'a' && parsed->body[1] == 0 && parsed->body[2] == 'b');
    }
    puts("[PASS] Login body and every two-fragment boundary");

    expect(login + host + type + "Content-Length: 128\r\n\r\n" + std::string(128, 'x'), Result::Complete);
    expect(login + host + type + "Content-Length: 129\r\n\r\n", Result::TooLarge);
    expect(login + host + type + "Content-Length: 99999999999999999999\r\n\r\n", Result::TooLarge);
    expect(login + host + type + "Content-Length: 0\r\n\r\n", Result::BadRequest);
    expect(login + host + type + "Content-Length: -1\r\n\r\n", Result::BadRequest);
    expect(login + host + type + "Content-Length: 01\r\n\r\n", Result::BadRequest);
    expect(login + host + type + "Content-Length: 3\r\n\r\nab", Result::NeedMore);
    puts("[PASS] Body size, incomplete body and numeric boundaries");

    expect(status + host + "\r\n", Result::BadRequest);
    expect(status + host + bearer + bearer + "\r\n", Result::BadRequest);
    expect(status + host + "Authorization: Bearer " + std::string(64, '0') + "\r\n\r\n", Result::BadRequest);
    expect(status + host + "Authorization: Bearer " + std::string(64, 'z') + "\r\n\r\n", Result::BadRequest);
    expect(status + host + "Authorization: Bearer " + std::string(63, 'a') + "\r\n\r\n", Result::BadRequest);
    expect(login + host + bearer + type + "Content-Length: 1\r\n\r\nx", Result::BadRequest);
    puts("[PASS] Authentication header validation and duplicate rejection");

    expect(login + host + type + "Content-Length: 1\r\nContent-Length: 1\r\n\r\nx", Result::BadRequest);
    expect(login + host + type + "Content-Length: 1\r\nTransfer-Encoding: chunked\r\n\r\nx", Result::BadRequest);
    expect(request + "GET / HTTP/1.1\r\n" + host + "\r\n", Result::BadRequest);
    expect(status + host + bearer + "Content-Length: 1\r\n\r\nx", Result::BadRequest);
    expect(status + host + bearer + "Cookie: session=abc\r\n\r\n", Result::BadRequest);
    puts("[PASS] Ambiguous framing, pipelining and cookie authentication rejected");

    {
        RequestParser parser;
        assert(parser.feed(request.data(), request.size()) == Result::Complete);
        assert(parser.feed("x", 1) == Result::BadRequest);
        assert(!parser.request());
    }
    expect("GET /api/status?token=abc HTTP/1.1\r\n" + host + bearer + "\r\n", Result::Unsupported);
    expect("POST /api/service/start HTTP/1.1\r\n" + host + "\r\n", Result::Unsupported);
    expect("GET / HTTP/1.0\r\n\r\n", Result::Unsupported);
    expect("GET / HTTP/1.1\n\n", Result::BadRequest);
    expect("GET / HTTP/1.1\r\n\r\n", Result::BadRequest);
    expect("GET / HTTP/1.1\r\n" + host + host + "\r\n", Result::BadRequest);
    puts("[PASS] Terminal parser state, strict routes and required Host");
    puts("Web request parser: PASS 6/6");
    return 0;
}
