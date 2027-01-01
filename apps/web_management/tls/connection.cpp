#include "connection.h"
#if defined(YUANXIANGOS_WEB_MANAGEMENT_FIXTURE)
#include <yuanxiangos/syscall.h>
namespace {
void close_trace(const char* text, int value) {
    char output[96]{};
    unsigned used = 0;
    while (*text && used < sizeof(output) - 16) output[used++] = *text++;
    unsigned magnitude = static_cast<unsigned>(value);
    if (value < 0) { output[used++] = '-'; magnitude = 0u - magnitude; }
    char digits[10]{};
    unsigned count = 0;
    do { digits[count++] = static_cast<char>('0' + magnitude % 10u); magnitude /= 10u; } while (magnitude);
    while (count) output[used++] = digits[--count];
    output[used++] = '\n';
    YuanxiangOS::UserABI::write_log(output, used);
}
}
#define CLOSE_TRACE(text, value) close_trace(text, value)
#else
#define CLOSE_TRACE(text, value) ((void)0)
#endif

namespace YuanxiangOS::Web::TLS {

bool Connection::equal(const char* a, const char* b) {
    if (!a || !b) return false;
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

Connection::Result Connection::classify_error(int result, bool reading) {
    const int error = wolfSSL_get_error(ssl_, result);
    if (state_ == State::Closing) {
        CLOSE_TRACE("[WEB-CLOSE] wolfSSL error=", error);
        CLOSE_TRACE("[WEB-CLOSE] local_notify=", local_notify_ ? 1 : 0);
    }
    if (error == WOLFSSL_ERROR_WANT_READ) return Result::WantRead;
    if (error == WOLFSSL_ERROR_WANT_WRITE) return Result::WantWrite;
    // Do not classify a transport EOF as authenticated TLS shutdown.
    // Only after our close_notify was sent may the application consider a
    // separate proof-of-receipt protocol for an already written response.
    const auto* adapter = static_cast<const IoAdapter*>(wolfSSL_GetIOReadCtx(ssl_));
    if (reading && state_ == State::Closing && local_notify_ &&
        error == SOCKET_PEER_CLOSED_E && adapter && adapter->transport_eof()) {
        state_ = State::Failed;
        return Result::TransportEof;
    }
    if (reading && error == WOLFSSL_ERROR_ZERO_RETURN) {
        WOLFSSL_ALERT_HISTORY history{};
        if (wolfSSL_get_alert_history(ssl_, &history) != WOLFSSL_SUCCESS ||
            history.last_rx.code != close_notify ||
            history.last_rx.level != alert_warning) return fail();
        peer_notify_ = true;
        state_ = State::Closing;
        return Result::PeerNotify;
    }
    return fail();
}

Connection::Result Connection::handshake() {
    if (state_ != State::Handshaking) return fail();
    const int result = wolfSSL_accept(ssl_);
    if (result != WOLFSSL_SUCCESS) return classify_error(result, false);
    if (!wolfSSL_is_init_finished(ssl_) ||
        !equal(wolfSSL_get_version(ssl_), "TLSv1.3")) return fail();
    const char* cipher = wolfSSL_get_cipher(ssl_);
    // NO_ERROR_STRINGS selects wolfSSL's internal suite name.
    // Both spellings identify exactly the same TLS 1.3 cipher suite.
    if (!equal(cipher, "TLS_AES_128_GCM_SHA256") &&
        !equal(cipher, "TLS13-AES128-GCM-SHA256")) return fail();
    state_ = State::Established;
    return Result::Complete;
}

Connection::Result Connection::read(char* buffer, int capacity, uint32_t& received) {
    received = 0;
    if (!established() || !buffer || capacity <= 0) return fail();
    const int result = wolfSSL_read(ssl_, buffer, capacity);
    if (result <= 0) return classify_error(result, true);
    if (result > capacity) return fail();
    received = static_cast<uint32_t>(result);
    return Result::Progress;
}

Connection::Result Connection::write(const char* buffer, int size, uint32_t& sent) {
    sent = 0;
    if (!established() || !buffer || size <= 0) return fail();
    const int result = wolfSSL_write(ssl_, buffer, size);
    if (result <= 0) return classify_error(result, false);
    if (result > size) return fail();
    sent = static_cast<uint32_t>(result);
    return result == size ? Result::Complete : Result::Progress;
}

}

namespace YuanxiangOS::Web::TLS {

Connection::Result Connection::shutdown() {
    if (state_ == State::Closed) return Result::Complete;
    if (state_ != State::Established && state_ != State::Closing) return fail();
    state_ = State::Closing;

    // Send our authenticated notification first, allowing HTTP clients
    // that wait for server EOF before replying with close_notify.
    // Never call wolfSSL_shutdown again merely to receive the peer alert:
    // the pinned library may report success on a raw transport error.
    if (!local_notify_) {
        const int result = wolfSSL_shutdown(ssl_);
        CLOSE_TRACE("[WEB-CLOSE] shutdown result=", result);
        if (result != WOLFSSL_SUCCESS && result != WOLFSSL_SHUTDOWN_NOT_DONE)
            return classify_error(result, false);
        WOLFSSL_ALERT_HISTORY history{};
        if (wolfSSL_get_alert_history(ssl_, &history) != WOLFSSL_SUCCESS ||
            history.last_tx.code != close_notify ||
            history.last_tx.level != alert_warning) return fail();
        local_notify_ = true;
    }

    // Authenticate the peer notification independently through TLS read.
    // Reject extra application bytes, raw EOF and unauthenticated alerts.
    if (!peer_notify_) {
        char unexpected_data[1]{};
        auto* adapter = static_cast<IoAdapter*>(wolfSSL_GetIOReadCtx(ssl_));
        if (adapter) adapter->reset_transport_eof();
        const int received = wolfSSL_read(ssl_, unexpected_data, sizeof(unexpected_data));
        CLOSE_TRACE("[WEB-CLOSE] read result=", received);
        CLOSE_TRACE("[WEB-CLOSE] raw EOF=", adapter && adapter->transport_eof() ? 1 : 0);
        if (received > 0) return fail();
        const Result result = classify_error(received, true);
        if (result != Result::PeerNotify) return result;
    }
    if (!local_notify_ || !peer_notify_) return fail();
    state_ = State::Closed;
    return Result::Complete;
}

}
