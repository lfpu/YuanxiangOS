#ifndef YUANXIANGOS_WEB_AUTH_AUDIT_H
#define YUANXIANGOS_WEB_AUTH_AUDIT_H

#include <stdint.h>

namespace YuanxiangOS::Web {

// Bounded service-local authentication audit. Serialized access only.
// No passwords, tokens, cookies, request bodies or arbitrary strings.
// This is not a persistent or tamper-proof kernel audit log.
class AuthAudit {
public:
    static constexpr uint32_t Capacity = 64;

    enum class Operation : uint8_t {
        Login = 1, Validate, Logout, Reconfigure, Disable, Confirm
    };
    enum class Outcome : uint8_t {
        Success = 1, Rejected, RateLimited, Unavailable,
        ResourceFailure, ClockFailure
    };

    struct Record {
        uint64_t sequence;
        uint64_t monotonic_ms;
        uint32_t peer;
        uint32_t principal;
        Operation operation;
        Outcome outcome;
    };

    bool append(uint64_t now, uint32_t peer, uint32_t principal,
                Operation operation, Outcome outcome) {
        if (sequence_ == UINT64_MAX) return false;
        if (operation < Operation::Login || operation > Operation::Confirm ||
            outcome < Outcome::Success || outcome > Outcome::ClockFailure) return false;
        // Failed authentication must not claim an authenticated principal.
        if (outcome != Outcome::Success) principal = 0;
        records_[next_] = {++sequence_, now, peer, principal, operation, outcome};
        next_ = (next_ + 1u) % Capacity;
        if (count_ < Capacity) ++count_;
        else if (overwritten_ != UINT64_MAX) ++overwritten_;
        return true;
    }

    bool read(uint32_t index, Record& output) const {
        output = {};
        if (index >= count_) return false;
        const uint32_t oldest = (next_ + Capacity - count_) % Capacity;
        output = records_[(oldest + index) % Capacity];
        return true;
    }

    uint32_t count() const { return count_; }
    uint64_t sequence() const { return sequence_; }
    uint64_t overwritten() const { return overwritten_; }

private:
    Record records_[Capacity]{};
    uint32_t count_ = 0;
    uint32_t next_ = 0;
    uint64_t sequence_ = 0;
    uint64_t overwritten_ = 0;
};

}
#endif
