#include "request_dispatch.h"

namespace YuanxiangOS::Web {

RequestDispatcher::Result RequestDispatcher::dispatch(
    const Request& request, const TransportContext& transport,
    SessionTable::Random random, void* random_context,
    StatusProvider status, void* status_context, Response& response) {
    response.clear();
    using AuthResult = AuthPolicy::Result;
    const bool secure = transport.secure_transport;
    const bool utc = transport.trusted_utc;
    const uint64_t now = transport.monotonic_ms;
    const bool security_ready = auth_.observe_security_state(utc, now);

    // Recheck route invariants at the dispatch boundary, independently
    // of the HTTP parser. Never trust a caller-constructed Request.
    switch (request.route) {
        case Route::Index:
            if (request.authenticated_header || request.body_size != 0)
                return response.result = Result::BadRequest;
            return response.result = secure && security_ready ? Result::Index : Result::Unavailable;

        case Route::Login: {
            if (request.authenticated_header || request.body_size == 0 ||
                request.body_size > MaxBodyBytes)
                return response.result = Result::BadRequest;
            const auto result = auth_.login(secure, utc, transport.peer, now,
                request.body, request.body_size, random, random_context, response.token);
            return response.result = result == AuthResult::Success ? Result::LoginSuccess : map(result);
        }

        case Route::Confirm: {
            if (!request.authenticated_header || request.body_size != 0)
                return response.result = Result::BadRequest;
            const auto result = auth_.confirm(secure, utc, request.token, now);
            return response.result = result == AuthResult::Success ? Result::ConfirmationSuccess : map(result);
        }

        case Route::Logout: {
            if (!request.authenticated_header || request.body_size != 0)
                return response.result = Result::BadRequest;
            const auto result = auth_.logout(secure, utc, request.token, now);
            return response.result = result == AuthResult::Success ? Result::LogoutSuccess : map(result);
        }

        case Route::Status: {
            if (!request.authenticated_header || request.body_size != 0)
                return response.result = Result::BadRequest;
            uint32_t principal = 0;
            const auto result = auth_.validate(secure, utc, request.token, now, principal);
            if (result != AuthResult::Success) return response.result = map(result);
            if (!principal || !status) return response.result = Result::Unavailable;
            if (!status(status_context, principal)) return response.result = Result::Forbidden;
            return response.result = Result::StatusSuccess;
        }

        default:
            return response.result = Result::BadRequest;
    }
}

}
