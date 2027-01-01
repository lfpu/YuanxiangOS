#ifndef YUANXIANGOS_WEB_REQUEST_HANDLER_H
#define YUANXIANGOS_WEB_REQUEST_HANDLER_H

#include "request_parser.h"
#include "status_provider.h"

namespace YuanxiangOS::Web {

// Handles one complete request after transport framing has been validated.
// Persistent buffers belong to the serialized service context, not its stack.
class RequestHandler {
public:
    RequestHandler(AuthPolicy& auth, const StatusProvider& provider)
        : auth_(auth), provider_(provider), dispatcher_(auth) {}

    RequestHandler(const RequestHandler&) = delete;
    RequestHandler& operator=(const RequestHandler&) = delete;

    bool handle(const RequestParser& parser, const TransportContext& transport,
                SessionTable::Random random, void* random_context) {
        clear();
        if (!transport.secure_transport || !transport.trusted_utc) {
            auth_.observe_security_state(transport.trusted_utc, transport.monotonic_ms);
            return false;
        }
        const auto* request = parser.request();
        if (!request) {
            auth_.observe_security_state(transport.trusted_utc, transport.monotonic_ms);
            response_.result = RequestDispatcher::Result::BadRequest;
        } else {
            dispatcher_.dispatch(*request, transport, random, random_context,
                                 collect_status, this, response_);
        }
        const bool ok = encode_response(response_, &body_, wire_);
        if (!ok && response_.result == RequestDispatcher::Result::LoginSuccess) {
            // Do not retain a session whose token could not be delivered.
            auth_.logout(transport.secure_transport, transport.trusted_utc,
                         response_.token, transport.monotonic_ms);
        }
        if (ok && response_.result == RequestDispatcher::Result::LoginSuccess) {
            pending_token_ = response_.token;
            pending_login_ = true;

        }
        response_.clear();
        body_.clear();
        return ok;
    }

    const WireBuffer& wire() const { return wire_; }

    // Commit only after the complete response and authenticated transport
    // completion have been confirmed by the connection owner.
    void complete_delivery() {
        pending_login_ = false;
        secure_clear(&pending_token_, sizeof(pending_token_));
        wire_.clear();
    }

    // Preserve only a short-lived, non-authorizing token when the complete
    // response was written but the authenticated peer omitted close_notify.
    // The TLS driver must independently establish that exact transport outcome.
    bool defer_login_confirmation(bool trusted_utc, uint64_t now) {
        if (!pending_login_) return false;
        if (!auth_.stage_login_confirmation(trusted_utc, now, pending_token_)) {
            cancel_delivery(trusted_utc, now);
            return false;
        }
        complete_delivery();
        return true;
    }

    void cancel_delivery(bool trusted_utc, uint64_t now) {
        auth_.observe_security_state(trusted_utc, now);
        clear();
    }

    ~RequestHandler() { clear(); }

    void clear() {
        if (pending_login_) {
            auth_.revoke_undelivered_login(pending_token_);
        }
        complete_delivery();
        response_.clear();
        body_.clear();
        wire_.clear();
    }

private:
    AuthPolicy& auth_;
    const StatusProvider& provider_;
    RequestDispatcher dispatcher_;
    RequestDispatcher::Response response_{};
    BodyBuffer body_{};
    WireBuffer wire_{};
    SessionTable::Token pending_token_{};

    bool pending_login_ = false;

    static bool collect_status(void* context, uint32_t principal) {
        auto& self = *static_cast<RequestHandler*>(context);
        return self.provider_.collect(principal, self.body_);
    }
};

}
#endif
