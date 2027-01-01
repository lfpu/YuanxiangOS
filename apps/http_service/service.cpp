#include <yuanxiangos/user_manifest.h>
YUANXIANGOS_SUPERVISED_MANIFEST(100, "HTTP Service", Service, ServiceMode);
#include <yuanxiangos/network.h>
#include "http_parser.h"
#include "http_response.h"

namespace U = YuanxiangOS::UserABI;
namespace N = YuanxiangOS::UserABI::Network;
namespace H = YuanxiangOS::Http;

namespace {
constexpr uint16_t Port = 8080;
constexpr uint32_t HeaderTimeout = 300;
constexpr uint32_t ResponseTimeout = 200;
constexpr uint32_t FinishTimeout = 200;

uint32_t remaining(uint32_t deadline) {
    const int32_t delta = static_cast<int32_t>(deadline - U::ticks());
    return delta > 0 ? static_cast<uint32_t>(delta) : 0;
}

bool send_all(uint32_t handle, const H::ResponseBuffer& response) {
    const uint32_t deadline = U::ticks() + ResponseTimeout;
    uint32_t offset = 0;
    while (offset < response.size()) {
        const uint32_t timeout = remaining(deadline);
        if (!timeout) return false;
        const int32_t event = N::wait(handle, N::Writable, timeout);
        if (event < 0 || !(event & N::Writable) || (event & N::Disconnected)) return false;
        const uint32_t count = response.size() - offset;
        const int32_t sent = N::write(handle, response.data() + offset, count);
        if (sent == U::WouldBlock) {
            if (U::sleep_ticks(1) != 0) return false;
            continue;
        }
        if (sent <= 0 || static_cast<uint32_t>(sent) > count) return false;
        offset += static_cast<uint32_t>(sent);
    }
    return true;
}

bool finish_response(uint32_t handle) {
    const uint32_t deadline = U::ticks() + FinishTimeout;
    while (remaining(deadline)) {
        const int32_t result = N::finish(handle);
        if (result == 0) return true;
        if (result != U::WouldBlock) return false;
        // Wait for bounded ACK progress without busy spinning.
        if (U::sleep_ticks(1) != 0) return false;
    }
    return false;
}

bool serve(uint32_t handle) {
    H::Parser parser;
    char input[256]{};
    const uint32_t deadline = U::ticks() + HeaderTimeout;
    auto result = H::Result::NeedMore;
    while (result == H::Result::NeedMore) {
        const uint32_t timeout = remaining(deadline);
        if (!timeout) break;
        const int32_t event = N::wait(handle, N::Readable, timeout);
        if (event == N::TimedOut) break;
        if (event < 0 || (event & N::Disconnected)) return false;
        if (!(event & N::Readable)) {
            if (U::sleep_ticks(1) != 0) return false;
            continue;
        }
        const int32_t count = N::read(handle, input, sizeof(input));
        if (count == U::WouldBlock) {
            if (U::sleep_ticks(1) != 0) return false;
            continue;
        }
        if (count <= 0 || static_cast<uint32_t>(count) > sizeof(input)) return false;
        result = parser.feed(input, static_cast<uint32_t>(count));
    }
    H::Request request{};
    const auto response = parser.request(request) ? H::route(request) : H::error_response(result);
    H::ResponseBuffer buffer;
    if (!buffer.build(response) || !send_all(handle, buffer)) return false;
    return finish_response(handle);
}
}

extern "C" [[noreturn]] __attribute__((section(".text.start"))) void _start() {
    const int32_t opened = N::open();
    if (opened <= 0) U::exit(1);
    const uint32_t listener = static_cast<uint32_t>(opened);
    const int32_t listening = N::listen(listener, Port);
    if (listening != 0) {
        constexpr char failed[] = "[HTTP-SERVICE] LISTEN FAILED\r\n";
        U::write_log(failed, sizeof(failed) - 1);
        N::close(listener);
        if (listening == U::PermissionDenied) U::exit(113);
        if (listening == N::ConnectionFailed) U::exit(111);
        if (listening == N::NoResources) U::exit(112);
        if (listening == N::NetworkUnavailable) U::exit(100);
        U::exit(122);
    }
    constexpr char marker[] = "[HTTP-SERVICE] LISTENING 8080\r\n";
    U::write_log(marker, sizeof(marker) - 1);
    for (;;) {
        const int32_t event = N::wait(listener, N::Acceptable, 100);
        if (event == N::TimedOut || event == U::WouldBlock) continue;
        if (event < 0 || (event & N::Disconnected)) break;
        if (!(event & N::Acceptable)) continue;
        const int32_t accepted = N::accept(listener);
        if (accepted == U::WouldBlock) continue;
        if (accepted <= 0) break;
        const uint32_t session = static_cast<uint32_t>(accepted);
        // Exactly one active request; no keep-alive or request pipelining.
        if (!serve(session)) N::close(session);
        U::yield();
    }
    N::close(listener);
    U::exit(3);
}
