#ifndef YUANXIANGOS_WEB_SESSION_TABLE_H
#define YUANXIANGOS_WEB_SESSION_TABLE_H

#include <stdint.h>
#include <stddef.h>

namespace YuanxiangOS::Web {

// Service-local session state. Never grants kernel capabilities.
// The caller must authenticate the principal before issuing a session.
// All operations execute in one serialized service context.
class SessionTable {
public:
    static constexpr size_t Capacity = 8;
    static constexpr size_t TokenBytes = 32;
    static constexpr uint64_t IdleMs = 300000;
    static constexpr uint64_t LifetimeMs = 1800000;
    static constexpr uint64_t ConfirmationMs = 15000;

    struct Token { uint8_t bytes[TokenBytes]; };
    enum class Result : uint8_t {
        Success, Unauthorized, Full, EntropyFailure, InvalidClock, InvalidArgument
    };
    using Random = bool (*)(void*, uint8_t*, size_t);

    Result issue(uint32_t authenticated_principal, uint64_t now,
                 Random random, void* context, Token& output) {
        wipe(output);
        if (!advance(now)) return Result::InvalidClock;
        if (!authenticated_principal || !random) return Result::InvalidArgument;
        Entry* available = nullptr;
        for (auto& entry : entries_)
            if (!entry.active && !available) available = &entry;
        if (!available) return Result::Full;
        Token candidate{};
        if (!random(context, candidate.bytes, TokenBytes) || empty(candidate)) {
            wipe(candidate);
            return Result::EntropyFailure;
        }
        bool duplicate = false;
        for (const auto& entry : entries_) {
            const bool matches = equal(entry.token, candidate);
            duplicate |= entry.active && matches;
        }
        if (duplicate) {
            wipe(candidate);
            return Result::EntropyFailure;
        }
        *available = {true, authenticated_principal, now, now, candidate, false, 0};
        output = candidate;
        wipe(candidate);
        return Result::Success;
    }

    Result validate(const Token& token, uint64_t now, uint32_t& principal) {
        principal = 0;
        if (!advance(now)) return Result::InvalidClock;
        Entry* match = find(token);
        if (!match || match->pending) return Result::Unauthorized;
        principal = match->principal;
        match->last_used = now;
        return Result::Success;
    }

    // A fully encoded login response can be staged for application-level
    // confirmation. Pending tokens cannot authorize any protected operation.
    Result stage_confirmation(const Token& token, uint64_t now) {
        if (!advance(now)) return Result::InvalidClock;
        Entry* match = find(token);
        if (!match || match->pending) return Result::Unauthorized;
        match->pending = true;
        match->confirmation_started = now;
        return Result::Success;
    }

    Result confirm(const Token& token, uint64_t now, uint32_t& principal) {
        principal = 0;
        if (!advance(now)) return Result::InvalidClock;
        Entry* match = find(token);
        if (!match) return Result::Unauthorized;
        // Idempotent confirmation supports a lost confirmation response.
        // The original absolute lifetime remains unchanged.
        if (match->pending) {
            match->pending = false;
            match->confirmation_started = 0;
            match->last_used = now;
        }
        principal = match->principal;
        return Result::Success;
    }

    Result revoke(const Token& token, uint64_t now) {
        if (!advance(now)) return Result::InvalidClock;
        Entry* match = find(token);
        if (!match) return Result::Unauthorized;
        clear(*match);
        return Result::Success;
    }

    void revoke_all() {
        for (auto& entry : entries_) clear(entry);
    }

    void revoke_principal(uint32_t principal) {
        for (auto& entry : entries_)
            if (entry.active && entry.principal == principal) clear(entry);
    }

    size_t count() const {
        size_t result = 0;
        for (const auto& entry : entries_) if (entry.active) ++result;
        return result;
    }

    SessionTable() = default;
    SessionTable(const SessionTable&) = delete;
    SessionTable& operator=(const SessionTable&) = delete;
    ~SessionTable() { revoke_all(); }

private:
    struct Entry {
        bool active;
        uint32_t principal;
        uint64_t issued;
        uint64_t last_used;
        Token token;
        bool pending;
        uint64_t confirmation_started;
    };
    Entry entries_[Capacity]{};
    uint64_t last_now_ = 0;
    bool initialized_ = false;
    bool clock_failed_ = false;

    static void wipe(Token& token) {
        volatile uint8_t* bytes = token.bytes;
        for (size_t i = 0; i < TokenBytes; ++i) bytes[i] = 0;
    }

    static bool empty(const Token& token) {
        uint8_t bits = 0;
        for (size_t i = 0; i < TokenBytes; ++i) bits |= token.bytes[i];
        return bits == 0;
    }

    static bool equal(const Token& a, const Token& b) {
        volatile uint8_t difference = 0;
        for (size_t i = 0; i < TokenBytes; ++i)
            difference = static_cast<uint8_t>(difference | (a.bytes[i] ^ b.bytes[i]));
        return difference == 0;
    }

    static void clear(Entry& entry) {
        wipe(entry.token);
        entry = {};
    }

    Entry* find(const Token& token) {
        Entry* match = nullptr;
        for (auto& entry : entries_) {
            const bool matches = equal(entry.token, token);
            if (entry.active && matches) match = &entry;
        }
        return match;
    }

    bool advance(uint64_t now) {
        if (clock_failed_) return false;
        if (initialized_ && now < last_now_) {
            revoke_all();
            clock_failed_ = true;
            return false;
        }
        initialized_ = true;
        last_now_ = now;
        for (auto& entry : entries_) {
            if (entry.active && (now - entry.issued >= LifetimeMs ||
                                 now - entry.last_used >= IdleMs ||
                                 (entry.pending && now - entry.confirmation_started >= ConfirmationMs))) clear(entry);
        }
        return true;
    }
};

}
#endif
