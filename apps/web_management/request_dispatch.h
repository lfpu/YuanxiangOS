#ifndef YUANXIANGOS_WEB_REQUEST_DISPATCH_H
#define YUANXIANGOS_WEB_REQUEST_DISPATCH_H

#include "request.h"
#include "auth_policy.h"

namespace YuanxiangOS::Web {

// Service-local request dispatch. No direct kernel capability grants.
// The transport must supply these facts from its actual TLS state.
struct TransportContext {
    bool secure_transport = false;
    bool trusted_utc = false;
    uint32_t peer = 0;
    uint64_t monotonic_ms = 0;
};

class RequestDispatcher {
public:
    enum class Result : uint8_t {
        Index, LoginSuccess, LogoutSuccess, StatusSuccess,
        BadRequest, Unauthorized, Forbidden, RateLimited, Unavailable, ConfirmationSuccess
    };

    struct Response {
        Result result = Result::Unavailable;
        SessionTable::Token token{};
        void clear() {
            secure_clear(&token, sizeof(token));
            result = Result::Unavailable;
        }
        Response() = default;
        Response(const Response&) = delete;
        Response& operator=(const Response&) = delete;
        ~Response() { clear(); }
    };

    // The supervisor-facing status provider must independently enforce
    // its own authorization. A session principal is not a capability.
    using StatusProvider = bool (*)(void*, uint32_t principal);

    explicit RequestDispatcher(AuthPolicy& auth) : auth_(auth) {}

    Result dispatch(const Request& request, const TransportContext& transport,
                    SessionTable::Random random, void* random_context,
                    StatusProvider status, void* status_context,
                    Response& response);

private:
    AuthPolicy& auth_;

    static Result map(AuthPolicy::Result result) {
        switch (result) {
            case AuthPolicy::Result::Rejected: return Result::Unauthorized;
            case AuthPolicy::Result::RateLimited: return Result::RateLimited;
            default: return Result::Unavailable;
        }
    }
};

}
#endif
