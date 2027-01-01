#ifndef YUANXIANGOS_TLS_CONNECTION_DRIVER_H
#define YUANXIANGOS_TLS_CONNECTION_DRIVER_H

#include "connection.h"
#include "wait_policy.h"

namespace YuanxiangOS::Web::TLS {

// Drives one serialized TLS connection using fixed operation deadlines.
// The caller retains ownership of WOLFSSL and the transport handle.
class ConnectionDriver {
public:
    using Result = Connection::Result;
    using Clock = uint32_t (*)(void*);
    static constexpr unsigned MaxSteps = 4096;

    ConnectionDriver(Connection& connection, const WaitPolicy& wait,
                     Clock clock, void* context)
        : connection_(connection), wait_(wait), clock_(clock), context_(context) {}

    bool handshake(uint32_t budget);
    bool read(char* buffer, int capacity, uint32_t& received, const Deadline& deadline);
    bool write(const char* buffer, uint32_t size, const Deadline& deadline);
    bool finish(uint32_t budget);

    Deadline deadline(uint32_t budget) const {
        return Deadline(clock_ ? clock_(context_) : 0, clock_ ? budget : 0);
    }

    bool established() const { return !failed_ && connection_.established(); }
    bool failed() const { return failed_; }
    bool close_transport_eof() const { return close_transport_eof_; }

private:
    Connection& connection_;
    const WaitPolicy& wait_;
    Clock clock_;
    void* context_;
    bool failed_ = false;
    bool close_transport_eof_ = false;

    bool fail() { failed_ = true; return false; }
    bool active(const Deadline& limit) const {
        return !failed_ && clock_ && !limit.expired(clock_(context_));
    }
    bool retry(Result result, const Deadline& limit);
};

}
#endif
