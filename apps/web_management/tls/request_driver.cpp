#include "request_driver.h"
#if defined(YUANXIANGOS_WEB_MANAGEMENT_FIXTURE)
#include <yuanxiangos/syscall.h>
namespace {
void request_trace(const char* text) {
    uint32_t length = 0;
    while (text[length]) ++length;
    YuanxiangOS::UserABI::write_log(text, length);
}
}
#define WEB_TRACE(text) request_trace(text)
#else
#define WEB_TRACE(text) ((void)0)
#endif

namespace YuanxiangOS::Web::TLS {

bool RequestDriver::observe(TransportContext& transport) {
    transport = {};
    transport.peer = peer_;
    transport.monotonic_ms = last_now_;
    if (!observe_ || !observe_(context_, transport.trusted_utc,
                               transport.monotonic_ms)) {
        transport.trusted_utc = false;
        transport.monotonic_ms = last_now_;
        return false;
    }
    if (transport.monotonic_ms < last_now_) {
        handler_.cancel_delivery(false, transport.monotonic_ms);
        return false;
    }
    last_now_ = transport.monotonic_ms;
    transport.secure_transport = connection_.established();
    return transport.trusted_utc;
}

bool RequestDriver::fail() {
    TransportContext transport{};
    const bool trusted = observe(transport);
    handler_.cancel_delivery(trusted, last_now_);
    return false;
}

bool RequestDriver::run() {
    if (used_) return false;
    used_ = true;
    handler_.clear();
    TransportContext transport{};
    if (!observe(transport)) return fail();
    if (!connection_.handshake(HandshakeBudget)) {
        WEB_TRACE("[WEB-DRIVER] HANDSHAKE FAILED\n");
        return fail();
    }

    // Keep plaintext input bounded and erase it immediately after parsing.
    RequestParser parser;
    char input[512]{};
    const auto read_limit = connection_.deadline(ReadBudget);
    for (unsigned step = 0; step < MaxReadSteps; ++step) {
        uint32_t received = 0;
        if (!connection_.read(input, sizeof(input), received, read_limit)) {
            secure_clear(input, sizeof(input));
            return fail();
        }
        if (!received || received > sizeof(input)) {
            secure_clear(input, sizeof(input));
            return fail();
        }
        const auto result = parser.feed(input, received);
        secure_clear(input, sizeof(input));
        if (result != ParseResult::NeedMore) break;
    }
    if (parser.result() == ParseResult::NeedMore) return fail();
    if (!observe(transport) || !transport.secure_transport) return fail();
    if (!handler_.handle(parser, transport, random_, random_context_)) {
        WEB_TRACE("[WEB-DRIVER] HANDLER FAILED\n");
        return fail();
    }
    if (!observe(transport) || !transport.secure_transport) return fail();

    const auto& wire = handler_.wire();
    if (!wire.valid() || !wire.size()) return fail();
    const auto write_limit = connection_.deadline(WriteBudget);
    if (!connection_.write(wire.data(), static_cast<uint32_t>(wire.size()),
                           write_limit)) {
        WEB_TRACE("[WEB-DRIVER] WRITE FAILED\n");
        return fail();
    }
    WEB_TRACE("[WEB-DRIVER] RESPONSE SENT\n");
    if (!connection_.finish(CloseBudget)) {
        WEB_TRACE("[WEB-DRIVER] AUTHENTICATED CLOSE FAILED\n");
        if (connection_.close_transport_eof()) {
            WEB_TRACE("[WEB-DRIVER] TRANSPORT EOF WITHOUT PEER NOTIFY\n");
            if (allow_confirmation_ && observe(transport) &&
                handler_.defer_login_confirmation(transport.trusted_utc, last_now_)) {
                confirmation_deferred_ = true;
                WEB_TRACE("[WEB-DRIVER] LOGIN CONFIRMATION PENDING\n");
                return false;
            }
        }
        return fail();
    }
    WEB_TRACE("[WEB-DRIVER] AUTHENTICATED CLOSE COMPLETE\n");
    // TLS is now closed, so established() is intentionally false. Only
    // trusted time and successful authenticated shutdown are required here.
    if (!observe(transport)) return fail();
    handler_.complete_delivery();
    return true;
}

}
