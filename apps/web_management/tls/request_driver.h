#ifndef YUANXIANGOS_TLS_REQUEST_DRIVER_H
#define YUANXIANGOS_TLS_REQUEST_DRIVER_H

#include "connection_driver.h"
#include "../request_handler.h"

namespace YuanxiangOS::Web::TLS {

// Serialized, single-request TLS exchange. The caller owns the socket,
// TLS session and persistent RequestHandler storage.
// All security observations must originate from trusted platform adapters.
class RequestDriver {
public:
    using Observe = bool (*)(void*, bool& trusted_utc, uint64_t& monotonic_ms);
    static constexpr uint32_t ReadBudget = 1000;
    static constexpr uint32_t WriteBudget = 500;
    static constexpr uint32_t CloseBudget = 500;
    static constexpr uint32_t HandshakeBudget = 500;
    static constexpr unsigned MaxReadSteps = MaxHeaderBytes + MaxBodyBytes;

    RequestDriver(ConnectionDriver& connection, RequestHandler& handler,
                  Observe observe, void* context, uint32_t peer,
                  SessionTable::Random random, void* random_context, bool allow_confirmation = false)
        : connection_(connection), handler_(handler), observe_(observe),
          context_(context), peer_(peer), random_(random),
          random_context_(random_context), allow_confirmation_(allow_confirmation) {}

    RequestDriver(const RequestDriver&) = delete;
    RequestDriver& operator=(const RequestDriver&) = delete;

    bool run();
    bool confirmation_deferred() const { return confirmation_deferred_; }

private:
    ConnectionDriver& connection_;
    RequestHandler& handler_;
    Observe observe_;
    void* context_;
    uint32_t peer_;
    SessionTable::Random random_;
    void* random_context_;
    bool allow_confirmation_ = false;
    bool confirmation_deferred_ = false;
    bool used_ = false;
    uint64_t last_now_ = 0;

    bool observe(TransportContext& transport);
    bool fail();
};

}
#endif
