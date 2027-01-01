#ifndef YUANXIANGOS_TLS_CONNECTION_H
#define YUANXIANGOS_TLS_CONNECTION_H

#include "io_adapter.h"

namespace YuanxiangOS::Web::TLS {

// One nonblocking TLS operation per step. No socket ownership here.
// The outer driver owns the deadline, readiness waits and TCP close.
class Connection {
public:
    enum class State : uint8_t {
        Handshaking, Established, Closing, Closed, Failed
    };
    enum class Result : uint8_t {
        Complete, Progress, WantRead, WantWrite, PeerNotify, Failed, TransportEof
    };

    explicit Connection(WOLFSSL* ssl) : ssl_(ssl) {
        if (!ssl_) state_ = State::Failed;
    }
    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;

    State state() const { return state_; }
    bool established() const { return state_ == State::Established; }
    Result handshake();
    Result read(char* buffer, int capacity, uint32_t& received);
    Result write(const char* buffer, int size, uint32_t& sent);
    Result shutdown();

private:
    WOLFSSL* ssl_;
    State state_ = State::Handshaking;
    bool peer_notify_ = false;
    bool local_notify_ = false;

    Result fail() {
        state_ = State::Failed;
        return Result::Failed;
    }
    Result classify_error(int result, bool reading);
    static bool equal(const char* a, const char* b);
};

}
#endif
