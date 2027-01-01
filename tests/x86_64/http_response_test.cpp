#include "../../apps/http_service/http_response.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>

using namespace YuanxiangOS::Http;

static std::string render(const Response& response) {
    ResponseBuffer buffer;
    assert(buffer.build(response));
    assert(buffer.size() <= ResponseCapacity);
    return std::string(buffer.data(), buffer.size());
}

int main() {
    Request request{};
    std::strcpy(request.target, "/health");
    auto output = render(route(request));
    assert(output.find("HTTP/1.1 200 OK\r\n") == 0);
    assert(output.find("Content-Length: 3\r\n") != std::string::npos);
    assert(output.find("Connection: close\r\n") != std::string::npos);
    assert(output.substr(output.find("\r\n\r\n") + 4) == "ok\n");
    request.method = Method::Head;
    output = render(route(request));
    assert(output.find("Content-Length: 3\r\n") != std::string::npos);
    assert(output.substr(output.find("\r\n\r\n") + 4).empty());
    request.method = Method::Get;
    std::strcpy(request.target, "/api/status");
    assert(route(request).status == 404);
    std::strcpy(request.target, "/admin");
    assert(route(request).status == 404);
    std::strcpy(request.target, "/");
    output = render(route(request));
    assert(output.find("YuanxiangOS HTTP service\n") != std::string::npos);
    output = render(error_response(Result::MethodNotAllowed));
    assert(output.find("HTTP/1.1 405") == 0);
    assert(output.find("Allow: GET, HEAD\r\n") != std::string::npos);
    assert(error_response(Result::TooLarge).status == 431);
    assert(error_response(Result::NeedMore).status == 408);
    assert(error_response(Result::BadRequest).status == 400);
    assert(error_response(Result::VersionNotSupported).status == 505);
    ResponseBuffer buffer;
    assert(buffer.build(route(request)));
    std::string oversized(ResponseCapacity + 1, 'x');
    assert(!buffer.build({200, "OK", oversized.c_str(), false}));
    assert(buffer.size() == 0);
    assert(!buffer.build({200, oversized.c_str(), "ok", false}));
    assert(buffer.size() == 0);
    std::memset(request.target, 'x', sizeof(request.target));
    assert(route(request).status == 400);
    std::puts("PASS: bounded HTTP response serialization, HEAD semantics, fixed public routes, no management exposure and overflow rejection");
}
