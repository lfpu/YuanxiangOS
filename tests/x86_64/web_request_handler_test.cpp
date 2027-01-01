#include <assert.h>
#include <stdio.h>
#include <string>
#include "../../apps/web_management/request_handler.h"

using namespace YuanxiangOS::Web;
namespace M = YuanxiangOS::Management;
namespace U = YuanxiangOS::UserABI;

// Host-only policy fixture. Real PBKDF2 has a separate integration test.
bool YuanxiangOS::Web::verify_password(const Credential& credential,
                                  const uint8_t* password, size_t bytes) {
    return valid_credential(credential) && password && bytes == 1 && password[0] == 'x';
}

static unsigned entropy_calls = 0;
static unsigned queries = 0;
static bool permitted = false;

static bool entropy(void*, uint8_t* output, size_t bytes) {
    ++entropy_calls;
    for (size_t i = 0; i < bytes; ++i)
        output[i] = static_cast<uint8_t>(entropy_calls + i);
    return true;
}
static bool authorize(void*, uint32_t principal) { return permitted && principal == 7; }
static int32_t enumerate(uint32_t, U::Service::Entry&) { ++queries; return 0; }
static int32_t inspect(uint32_t, U::Service::Status&) { return U::PermissionDenied; }
static int32_t memory(U::SystemQuery::MemoryInfo& out) {
    out = {1024, 512, 128, 384, 4096};
    return 0;
}
static int32_t processes(U::SystemQuery::ProcessList& out) { out = {}; return 0; }
static int32_t network(U::Network::Status& out) { out = {}; return 0; }

int main() {
    AuthPolicy auth;
    Credential credential{};
    credential.version = Credential::Version;
    credential.principal = 7;
    credential.iterations = Credential::Iterations;
    credential.salt[0] = 1;
    credential.verifier[0] = 1;
    assert(auth.configure(credential));
    StatusProvider provider({enumerate, inspect, memory, processes, network}, authorize, nullptr);
    RequestHandler handler(auth, provider);
    TransportContext transport{};
    const std::string host = "Host: yuanxiangos-test.invalid\r\n";
    const std::string login = "POST /api/login HTTP/1.1\r\n" + host +
        "Content-Type: application/octet-stream\r\nContent-Length: 1\r\n\r\nx";

    const auto handle = [&](const std::string& input) {
        RequestParser parser;
        parser.feed(input.data(), input.size());
        return handler.handle(parser, transport, entropy, nullptr);
    };
    const auto wire = [&]() {
        return std::string(handler.wire().data(), handler.wire().size());
    };

    assert(!handle(login));
    assert(handler.wire().size() == 0 && entropy_calls == 0);
    transport.secure_transport = true;
    assert(!handle(login));
    transport.trusted_utc = true;
    assert(entropy_calls == 0);
    puts("[PASS] No response or credential processing on insecure transport");

    assert(handle(login));
    const auto login_response = wire();
    const auto start = login_response.find("{\"token\":\"");
    assert(start != std::string::npos);
    const std::string token = login_response.substr(start + 10, 64);
    assert(token.size() == 64 && auth.session_count() == 1 && entropy_calls == 1);
    handler.complete_delivery();
    assert(handle("invalid\r\n"));
    assert(wire().find("400 Bad Request") != std::string::npos);
    assert(wire().find(token) == std::string::npos);
    puts("[PASS] Login response and malformed-request token isolation");

    const std::string header = "Authorization: Bearer " + token + "\r\n";
    const std::string status = "GET /api/status HTTP/1.1\r\n" + host + header + "\r\n";
    assert(handle(status));
    assert(wire().find("403 Forbidden") != std::string::npos && queries == 0);
    permitted = true;
    assert(handle(status));
    assert(wire().find("200 OK") == 9 && queries == 1);
    assert(wire().find("\"total_pages\":1024") != std::string::npos);
    assert(wire().find(token) == std::string::npos);
    puts("[PASS] Authorized status response through actual snapshot encoder");

    const std::string logout = "POST /api/logout HTTP/1.1\r\n" + host + header + "Content-Length: 0\r\n\r\n";
    assert(handle(logout));
    assert(wire().find("logged_out") != std::string::npos);
    assert(auth.session_count() == 0);
    assert(handle(status));
    assert(wire().find("401 Unauthorized") != std::string::npos && queries == 1);
    puts("[PASS] Logout invalidates subsequent status access");

    assert(handle(login));
    assert(auth.session_count() == 1);
    handler.complete_delivery();
    transport.trusted_utc = false;
    assert(!handle("invalid\r\n"));
    assert(handler.wire().size() == 0 && auth.session_count() == 0);
    handler.clear();
    assert(handler.wire().size() == 0);
    puts("[PASS] UTC loss revokes sessions even on malformed input");
    transport.trusted_utc = true;
    transport.monotonic_ms = 1000;
    assert(handle(login));
    assert(auth.session_count() == 1);
    assert(auth.observe_security_state(true, 1001));
    handler.clear();
    assert(auth.session_count() == 0 && auth.configured());
    assert(handler.wire().size() == 0);
    puts("[PASS] Abandoned delivery revokes session without replaying stale clock");

    transport.monotonic_ms = 1002;
    assert(handle(login));
    assert(auth.session_count() == 1);
    handler.cancel_delivery(true, 1003);
    assert(auth.session_count() == 0 && auth.configured());
    assert(handler.wire().size() == 0);
    handler.cancel_delivery(true, 1004);
    assert(auth.session_count() == 0 && auth.configured());
    puts("[PASS] Failed delivery revokes session, clears wire and permits repeated cleanup");

    transport.monotonic_ms = 1005;
    assert(handle(login));
    assert(auth.session_count() == 1);
    handler.complete_delivery();
    assert(handler.wire().size() == 0);
    handler.clear();
    assert(auth.session_count() == 1);
    puts("[PASS] Completed delivery retains session but clears sensitive response storage");
    transport.trusted_utc = false;
    assert(!handle("invalid\r\n"));
    assert(auth.session_count() == 0);
    transport.trusted_utc = true;
    transport.monotonic_ms = LoginRateLimit::WindowMs + 1005;
    assert(handle(login));
    const auto pending_response = wire();
    const auto pending_start = pending_response.find("{\"token\":\"");
    assert(pending_start != std::string::npos);
    const std::string pending_token = pending_response.substr(pending_start + 10, 64);
    const std::string pending_header = "Authorization: Bearer " + pending_token + "\r\n";
    assert(handler.defer_login_confirmation(true, transport.monotonic_ms));
    assert(handler.wire().size() == 0 && auth.session_count() == 1);
    handler.clear();
    assert(auth.session_count() == 1);
    const unsigned before_queries = queries;
    assert(handle("GET /api/status HTTP/1.1\r\n" + host + pending_header + "\r\n"));
    assert(wire().find("401 Unauthorized") != std::string::npos);
    assert(queries == before_queries);
    assert(handle("POST /api/confirm HTTP/1.1\r\n" + host + pending_header + "Content-Length: 0\r\n\r\n"));
    assert(wire().find("{\"result\":\"confirmed\"}") != std::string::npos);
    handler.complete_delivery();
    assert(handle("GET /api/status HTTP/1.1\r\n" + host + pending_header + "\r\n"));
    assert(wire().find("200 OK") == 9 && queries == before_queries + 1);
    assert(handle("POST /api/logout HTTP/1.1\r\n" + host + pending_header + "Content-Length: 0\r\n\r\n"));
    assert(auth.session_count() == 0);
    puts("[PASS] Deferred delivery cannot authorize status before explicit confirmation");
    printf("Web request handler: PASS 9/9 instance_bytes=%zu\n", sizeof(RequestHandler));
    return 0;
}
