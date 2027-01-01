#ifndef YUANXIANGOS_WEB_AUTH_POLICY_H
#define YUANXIANGOS_WEB_AUTH_POLICY_H

#include "credential.h"
#include "rate_limit.h"
#include "session_table.h"
#include "auth_audit.h"

namespace YuanxiangOS::Web {

// Serialized service-local authentication coordinator.
// Transport state must be supplied by the trusted TLS adapter, never HTTP input.
// Authentication does not confer any kernel management capability.
class AuthPolicy {
public:
    enum class Result : uint8_t {
        Success, Unavailable, Rejected, RateLimited, SessionUnavailable
    };

    AuthPolicy() = default;
    AuthPolicy(const AuthPolicy&) = delete;
    AuthPolicy& operator=(const AuthPolicy&) = delete;
    ~AuthPolicy() { disable(); }

    // Internal configuration primitive. External administrative requests
    // must use configure_audited and disable_audited after authorization.
    bool configure(const Credential& credential) {
        disable();
        if (clock_failed_ || audit_failed_ || !valid_credential(credential)) return false;
        credential_ = credential;
        configured_ = true;
        return true;
    }

    bool configure_audited(const Credential& credential, uint64_t now) {
        if (!advance_clock(now)) {
            record_result(now, 0, 0, AuthAudit::Operation::Reconfigure, Result::Unavailable);
            return false;
        }
        const bool configured = configure(credential);
        return record_result(now, 0, 0, AuthAudit::Operation::Reconfigure,
            configured ? Result::Success : Result::Rejected) == Result::Success;
    }

    bool disable_audited(uint64_t now) {
        const bool valid_clock = advance_clock(now);
        disable();
        return record_result(now, 0, 0, AuthAudit::Operation::Disable,
            valid_clock ? Result::Success : Result::Unavailable) == Result::Success;
    }

    void disable() {
        configured_ = false;
        sessions_.revoke_all();
        secure_clear(&credential_, sizeof(credential_));
    }

    Result login(bool secure_transport, bool trusted_utc,
                 uint32_t peer, uint64_t now,
                 const uint8_t* password, size_t bytes,
                 SessionTable::Random random, void* context,
                 SessionTable::Token& output) {
        using Operation = AuthAudit::Operation;
        secure_clear(&output, sizeof(output));
        if (!ready(secure_transport, trusted_utc, now))
            return record_result(now, peer, 0, Operation::Login, Result::Unavailable);
        const auto admitted = limiter_.admit(peer, now);
        if (admitted == LoginRateLimit::Result::InvalidClock) {
            clock_failed_ = true;
            disable();
            return record_result(now, peer, 0, Operation::Login, Result::Unavailable);
        }
        if (admitted != LoginRateLimit::Result::Allowed)
            return record_result(now, peer, 0, Operation::Login, Result::RateLimited);
        if (!verify_password(credential_, password, bytes))
            return record_result(now, peer, 0, Operation::Login, Result::Rejected);
        const auto issued = sessions_.issue(credential_.principal, now, random, context, output);
        if (issued == SessionTable::Result::InvalidClock) {
            clock_failed_ = true;
            disable();
            return record_result(now, peer, 0, Operation::Login, Result::Unavailable);
        }
        const Result result = record_result(now, peer, credential_.principal, Operation::Login,
            issued == SessionTable::Result::Success ? Result::Success : Result::SessionUnavailable);
        if (result != Result::Success) secure_clear(&output, sizeof(output));
        return result;
    }

    Result validate(bool secure_transport, bool trusted_utc,
                    const SessionTable::Token& token, uint64_t now,
                    uint32_t& principal) {
        using Operation = AuthAudit::Operation;
        principal = 0;
        if (!ready(secure_transport, trusted_utc, now))
            return record_result(now, 0, 0, Operation::Validate, Result::Unavailable);
        const auto result = sessions_.validate(token, now, principal);
        if (result == SessionTable::Result::InvalidClock) {
            clock_failed_ = true;
            disable();
            principal = 0;
            return record_result(now, 0, 0, Operation::Validate, Result::Unavailable);
        }
        if (result != SessionTable::Result::Success || principal != credential_.principal) {
            principal = 0;
            return record_result(now, 0, 0, Operation::Validate, Result::Rejected);
        }
        const Result recorded = record_result(now, 0, principal, Operation::Validate, Result::Success);
        if (recorded != Result::Success) principal = 0;
        return recorded;
    }

    Result logout(bool secure_transport, bool trusted_utc,
                  const SessionTable::Token& token, uint64_t now) {
        using Operation = AuthAudit::Operation;
        if (!ready(secure_transport, trusted_utc, now))
            return record_result(now, 0, 0, Operation::Logout, Result::Unavailable);
        const auto result = sessions_.revoke(token, now);
        if (result == SessionTable::Result::InvalidClock) {
            clock_failed_ = true;
            disable();
            return record_result(now, 0, 0, Operation::Logout, Result::Unavailable);
        }
        return record_result(now, 0, credential_.principal, Operation::Logout,
            result == SessionTable::Result::Success ? Result::Success : Result::Rejected);
    }

    // Stage only through the trusted, serialized response-delivery path.
    // This is not an externally callable authentication operation.
    bool stage_login_confirmation(bool trusted_utc, uint64_t now,
                                  const SessionTable::Token& token) {
        if (!ready(true, trusted_utc, now)) return false;
        const auto result = sessions_.stage_confirmation(token, now);
        if (result == SessionTable::Result::InvalidClock) {
            clock_failed_ = true;
            disable();
        }
        return result == SessionTable::Result::Success;
    }

    Result confirm(bool secure_transport, bool trusted_utc,
                   const SessionTable::Token& token, uint64_t now) {
        using Operation = AuthAudit::Operation;
        if (!ready(secure_transport, trusted_utc, now))
            return record_result(now, 0, 0, Operation::Confirm, Result::Unavailable);
        uint32_t principal = 0;
        const auto result = sessions_.confirm(token, now, principal);
        if (result == SessionTable::Result::InvalidClock) {
            clock_failed_ = true;
            disable();
            return record_result(now, 0, 0, Operation::Confirm, Result::Unavailable);
        }
        if (result != SessionTable::Result::Success || principal != credential_.principal)
            return record_result(now, 0, 0, Operation::Confirm, Result::Rejected);
        return record_result(now, 0, principal, Operation::Confirm, Result::Success);
    }

    // Internal rollback of an undelivered login. Reuse the last observed
    // clock rather than replaying the original login timestamp.
    // This operation never grants authority or refreshes a session.
    void revoke_undelivered_login(const SessionTable::Token& token) {
        if (!configured_ || clock_failed_ || audit_failed_) return;
        (void)logout(true, true, token, last_now_);
    }
    // Observe transport-independent security state on every request,
    // including public routes and requests rejected before authentication.
    bool observe_security_state(bool trusted_utc, uint64_t now) {
        if (!advance_clock(now)) return false;
        if (!trusted_utc) sessions_.revoke_all();
        return trusted_utc;
    }

    const AuthAudit& audit() const { return audit_; }
    bool configured() const { return configured_; }
    size_t session_count() const { return sessions_.count(); }

private:
    AuthAudit audit_{};
    Credential credential_{};
    LoginRateLimit limiter_{};
    SessionTable sessions_{};
    bool configured_ = false;
    bool clock_initialized_ = false;
    bool clock_failed_ = false;
    bool audit_failed_ = false;
    uint64_t last_now_ = 0;

    Result record_result(uint64_t now, uint32_t peer, uint32_t principal,
                         AuthAudit::Operation operation, Result result) {
        using Outcome = AuthAudit::Outcome;
        Outcome outcome = Outcome::Unavailable;
        switch (result) {
            case Result::Success: outcome = Outcome::Success; break;
            case Result::Rejected: outcome = Outcome::Rejected; break;
            case Result::RateLimited: outcome = Outcome::RateLimited; break;
            case Result::SessionUnavailable: outcome = Outcome::ResourceFailure; break;
            case Result::Unavailable:
                outcome = clock_failed_ ? Outcome::ClockFailure : Outcome::Unavailable;
                break;
        }
        if (!audit_.append(now, peer, principal, operation, outcome)) {
            audit_failed_ = true;
            disable();
            return Result::Unavailable;
        }
        return result;
    }

    bool advance_clock(uint64_t now) {
        if (clock_failed_ || audit_failed_) return false;
        if (clock_initialized_ && now < last_now_) {
            clock_failed_ = true;
            disable();
            return false;
        }
        clock_initialized_ = true;
        last_now_ = now;
        return true;
    }

    bool ready(bool secure_transport, bool trusted_utc, uint64_t now) {
        if (!advance_clock(now)) return false;
        if (!trusted_utc) sessions_.revoke_all();
        return configured_ && secure_transport && trusted_utc;
    }
};

}
#endif
