#include "connection_driver.h"
#if defined(YUANXIANGOS_WEB_MANAGEMENT_FIXTURE)
#include <yuanxiangos/syscall.h>
namespace {
void wait_trace(const char* text) {
    uint32_t length = 0;
    while (text[length]) ++length;
    YuanxiangOS::UserABI::write_log(text, length);
}
}
#define WAIT_TRACE(text) wait_trace(text)
#else
#define WAIT_TRACE(text) ((void)0)
#endif

namespace YuanxiangOS::Web::TLS {

bool ConnectionDriver::retry(Result result, const Deadline& limit) {
    if (!active(limit)) return fail();
    if (result == Result::Progress) return true;
    namespace N = UserABI::Network;
    uint32_t mask = 0;
    if (result == Result::WantRead) mask = N::Readable;
    else if (result == Result::WantWrite) mask = N::Writable;
    else return fail();
    const auto waited = wait_.wait(mask, limit);
    if (waited != WaitPolicy::Result::Ready) {
        if (connection_.state() == Connection::State::Closing) {
            switch (waited) {
                case WaitPolicy::Result::Timeout:
                    WAIT_TRACE("[WEB-CLOSE] WAIT TIMEOUT\n"); break;
                case WaitPolicy::Result::Disconnected:
                    WAIT_TRACE("[WEB-CLOSE] WAIT DISCONNECTED\n"); break;
                default:
                    WAIT_TRACE("[WEB-CLOSE] WAIT FAILED\n"); break;
            }
        }
        return fail();
    }
    return active(limit) ? true : fail();
}

bool ConnectionDriver::handshake(uint32_t budget) {
    const auto limit = deadline(budget);
    for (unsigned step = 0; step < MaxSteps && active(limit); ++step) {
        const auto result = connection_.handshake();
        if (result == Result::Complete)
            return established() && active(limit) ? true : fail();
        if (!retry(result, limit)) return false;
    }
    return fail();
}

bool ConnectionDriver::read(char* buffer, int capacity, uint32_t& received,
                            const Deadline& limit) {
    received = 0;
    if (!buffer || capacity <= 0 || !established()) return fail();
    for (unsigned step = 0; step < MaxSteps && active(limit); ++step) {
        const auto result = connection_.read(buffer, capacity, received);
        if (result == Result::Progress && received > 0)
            return active(limit) ? true : fail();
        if (!retry(result, limit)) return false;
    }
    return fail();
}

}

namespace YuanxiangOS::Web::TLS {

bool ConnectionDriver::write(const char* buffer, uint32_t size, const Deadline& limit) {
    if (!buffer || !size || !established()) return fail();
    uint32_t offset = 0;
    for (unsigned step = 0; step < MaxSteps && active(limit); ++step) {
        uint32_t count = size - offset;
        if (count > UserABI::Network::MaxTransfer) count = UserABI::Network::MaxTransfer;
        uint32_t sent = 0;
        const auto result = connection_.write(buffer + offset, static_cast<int>(count), sent);
        if (sent > count) return fail();
        if (result == Result::Complete || result == Result::Progress) {
            if (!sent) return fail();
            offset += sent;
            if (offset == size) return active(limit) ? true : fail();
            continue;
        }
        // A retry must use the same buffer address and length.
        if (sent || !retry(result, limit)) return fail();
    }
    return fail();
}

bool ConnectionDriver::finish(uint32_t budget) {
    const auto limit = deadline(budget);
    for (unsigned step = 0; step < MaxSteps && active(limit); ++step) {
        const auto result = connection_.shutdown();
        if (result == Result::TransportEof) {
            close_transport_eof_ = active(limit);
            return fail();
        }
        if (result == Result::Complete)
            return connection_.state() == Connection::State::Closed && active(limit) ? true : fail();

        // A disconnected readiness event can represent either TCP FIN or
        // reset. Perform exactly one final TLS read to distinguish them.
        // The readiness event itself never proves authenticated closure.
        if (result == Result::WantRead) {
            const auto waited = wait_.wait(UserABI::Network::Readable, limit);
            if (!active(limit)) return fail();
            if (waited == WaitPolicy::Result::Disconnected) {
                WAIT_TRACE("[WEB-CLOSE] FINAL READ AFTER DISCONNECT\n");
                const auto final_result = connection_.shutdown();
                if (final_result == Result::TransportEof) {
                    close_transport_eof_ = active(limit);
                    return fail();
                }
                if (final_result == Result::Complete)
                    return connection_.state() == Connection::State::Closed && active(limit) ? true : fail();
                return fail();
            }
            if (waited != WaitPolicy::Result::Ready) return fail();
            continue;
        }
        if (!retry(result, limit)) return false;
    }
    return fail();
}

}
