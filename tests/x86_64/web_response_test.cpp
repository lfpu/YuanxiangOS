#include <assert.h>
#include <stdio.h>
#include <string>
#include "../../apps/web_management/response.h"

using namespace YuanxiangOS::Web;
using Result = RequestDispatcher::Result;

static std::string verify_wire(const WireBuffer& wire, const char* status) {
    assert(wire.valid() && wire.data() && wire.size());
    const std::string text(wire.data(), wire.size());
    assert(text.find(std::string("HTTP/1.1 ") + status + "\r\n") == 0);
    const auto boundary = text.find("\r\n\r\n");
    assert(boundary != std::string::npos);
    const auto length = text.find("Content-Length: ");
    assert(length != std::string::npos && length < boundary);
    const auto payload = text.substr(boundary + 4);
    assert(std::stoull(text.substr(length + 16)) == payload.size());
    assert(text.find("Connection: close\r\n") != std::string::npos);
    assert(text.find("Cache-Control: no-store, private\r\n") != std::string::npos);
    assert(text.find("X-Content-Type-Options: nosniff\r\n") != std::string::npos);
    assert(text.find("X-Frame-Options: DENY\r\n") != std::string::npos);
    assert(text.find("Access-Control-Allow-Origin:") == std::string::npos);
    assert(text.find("Set-Cookie:") == std::string::npos);
    return payload;
}

int main() {
    RequestDispatcher::Response response;
    WireBuffer wire;
    response.result = Result::Index;
    assert(encode_response(response, nullptr, wire));
    const auto page = verify_wire(wire, "200 OK");
    const std::string page_wire(wire.data(), wire.size());
    assert(page.find("<!doctype html>") == 0);
    assert(page.find("YuanxiangOS Server Manager") != std::string::npos);
    assert(page.find("type=\"password\"") != std::string::npos);
    assert(page.find("/api/login") != std::string::npos);
    assert(page.find("/api/status") != std::string::npos);
    assert(page.find("/api/logout") != std::string::npos);
    assert(page.find("localStorage") == std::string::npos);
    assert(page.find("sessionStorage") == std::string::npos);
    assert(page.find("innerHTML") == std::string::npos);
    assert(page_wire.find("Content-Type: text/html; charset=utf-8\r\n") != std::string::npos);
    assert(page_wire.find("script-src 'sha256-") != std::string::npos);
    assert(page_wire.find("connect-src 'self'") != std::string::npos);
    assert(page_wire.find("form-action 'none'") != std::string::npos);
    assert(page_wire.find("unsafe-inline") == std::string::npos);
    assert(page_wire.find("unsafe-eval") == std::string::npos);
    puts("[PASS] HTTP framing and security headers");

    response.result = Result::LoginSuccess;
    assert(!encode_response(response, nullptr, wire));
    assert(wire.size() == 0);
    for (auto& byte : response.token.bytes) byte = 0xab;
    assert(encode_response(response, nullptr, wire));
    std::string expected = "{\"token\":\"";
    for (size_t i = 0; i < SessionTable::TokenBytes; ++i) expected += "ab";
    expected += "\"}\n";
    assert(verify_wire(wire, "200 OK") == expected);
    response.result = Result::Unauthorized;
    assert(encode_response(response, nullptr, wire));
    assert(verify_wire(wire, "401 Unauthorized") == "{\"error\":\"unauthorized\"}\n");
    const std::string text(wire.data(), wire.size());
    assert(text.find("WWW-Authenticate: Bearer\r\n") != std::string::npos);
    assert(text.find(std::string(16, 'a')) == std::string::npos);
    assert(text.find("abababababababab") == std::string::npos);
    puts("[PASS] Token encoding and stale-token exclusion");

    struct ErrorCase { Result result; const char* status; };
    const ErrorCase errors[] = {
        {Result::BadRequest, "400 Bad Request"},
        {Result::Forbidden, "403 Forbidden"},
        {Result::RateLimited, "429 Too Many Requests"},
        {Result::Unavailable, "503 Service Unavailable"},
        {Result::LogoutSuccess, "200 OK"}
    };
    for (const auto& item : errors) {
        response.result = item.result;
        assert(encode_response(response, nullptr, wire));
        assert(!verify_wire(wire, item.status).empty());
    }
    puts("[PASS] Result-to-HTTP status mapping");

    BodyBuffer body;
    response.result = Result::StatusSuccess;
    assert(!encode_response(response, nullptr, wire));
    assert(!encode_response(response, &body, wire));
    assert(body.append("{\"services\":[]}"));
    assert(encode_response(response, &body, wire));
    assert(verify_wire(wire, "200 OK") == "{\"services\":[]}");
    body.clear();
    const std::string maximum(ResponseBodyCapacity, 'x');
    assert(body.append(maximum.data(), maximum.size()));
    assert(encode_response(response, &body, wire));
    assert(verify_wire(wire, "200 OK") == maximum);
    assert(!body.append("x"));
    assert(!encode_response(response, &body, wire));
    assert(wire.size() == 0);
    puts("[PASS] Authorized status payload and response capacity boundaries");

    ResponseBuffer<20> small;
    assert(small.decimal(UINT64_MAX));
    assert(std::string(small.data(), small.size()) == "18446744073709551615");
    assert(!small.append("x"));
    assert(!small.valid() && small.size() == 0 && !small.data());
    assert(!small.append("retry"));
    small.clear();
    assert(small.decimal(0));
    assert(std::string(small.data(), small.size()) == "0");
    const char* raw = small.data();
    small.clear();
    for (size_t i = 0; i < 20; ++i) assert(raw[i] == 0);
    assert(!small.append(nullptr));
    puts("[PASS] Buffer overflow, integer limits and secure clearing");

    response.result = static_cast<Result>(255);
    assert(!encode_response(response, nullptr, wire));
    assert(wire.size() == 0);
    puts("[PASS] Unknown response state rejected");
    puts("Web response encoder: PASS 6/6");
    return 0;
}
