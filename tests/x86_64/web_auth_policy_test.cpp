#include <assert.h>
#include <stdio.h>
#include "../../apps/web_management/auth_policy.h"

using namespace YuanxiangOS::Web;
using Result = AuthPolicy::Result;
using Token = SessionTable::Token;

// Test-only authentication seam. Real PBKDF2 is tested separately.
static unsigned verification_calls = 0;
bool YuanxiangOS::Web::verify_password(const Credential& credential,
                                  const uint8_t* password, size_t bytes) {
    ++verification_calls;
    return valid_credential(credential) && password && bytes == 1 && password[0] == 42;
}

struct EntropyFixture {
    unsigned calls = 0;
    bool fail = false;
};

static bool random_fixture(void* context, uint8_t* output, size_t size) {
    auto& fixture = *static_cast<EntropyFixture*>(context);
    ++fixture.calls;
    for (size_t i = 0; i < size; ++i)
        output[i] = static_cast<uint8_t>(fixture.calls + i);
    return !fixture.fail;
}

static Credential credential(uint32_t principal = 7) {
    Credential value{};
    value.version = Credential::Version;
    value.principal = principal;
    value.iterations = Credential::Iterations;
    value.salt[0] = 1;
    value.verifier[0] = 1;
    return value;
}

static bool empty(const Token& token) {
    return !nonzero(token.bytes, sizeof(token.bytes));
}

int main() {
    const uint8_t good = 42, bad = 41;
    {
        AuthPolicy auth;
        EntropyFixture entropy;
        Token token{};
        verification_calls = 0;
        assert(auth.login(true, true, 1, 0, &good, 1, random_fixture, &entropy, token) == Result::Unavailable);
        assert(auth.configure(credential()));
        assert(auth.login(false, true, 1, 0, &good, 1, random_fixture, &entropy, token) == Result::Unavailable);
        assert(auth.login(true, false, 1, 0, &good, 1, random_fixture, &entropy, token) == Result::Unavailable);
        assert(verification_calls == 0 && entropy.calls == 0 && empty(token));
        puts("[PASS] Unconfigured, plaintext and untrusted-time login rejected before KDF");
    }
    {
        AuthPolicy auth;
        EntropyFixture entropy;
        Token token{};
        assert(auth.configure(credential()));
        verification_calls = 0;
        for (unsigned i = 0; i < LoginRateLimit::PeerLimit; ++i)
            assert(auth.login(true, true, 1, 0, &bad, 1, random_fixture, &entropy, token) == Result::Rejected);
        assert(auth.login(true, true, 1, 1, &good, 1, random_fixture, &entropy, token) == Result::RateLimited);
        assert(verification_calls == LoginRateLimit::PeerLimit && entropy.calls == 0);
        assert(auth.login(true, true, 1, LoginRateLimit::WindowMs, &good, 1, random_fixture, &entropy, token) == Result::Success);
        assert(auth.session_count() == 1);
        puts("[PASS] Rate limiting precedes password verification and token issuance");
    }
    {
        AuthPolicy auth;
        EntropyFixture entropy;
        Token token{};
        uint32_t principal = 99;
        assert(auth.configure(credential()));
        assert(auth.login(true, true, 1, 0, &good, 1, random_fixture, &entropy, token) == Result::Success);
        assert(auth.validate(false, true, token, 1, principal) == Result::Unavailable && principal == 0);
        assert(auth.validate(true, true, token, 1, principal) == Result::Success && principal == 7);
        assert(auth.logout(true, true, token, 2) == Result::Success);
        assert(auth.validate(true, true, token, 2, principal) == Result::Rejected && principal == 0);
        puts("[PASS] Authenticated identity binding, transport gate and logout");
    }
    {
        AuthPolicy auth;
        EntropyFixture entropy;
        Token token{};
        uint32_t principal = 99;
        assert(auth.configure(credential()));
        assert(auth.login(true, true, 1, 0, &good, 1, random_fixture, &entropy, token) == Result::Success);
        assert(auth.validate(true, false, token, 1, principal) == Result::Unavailable);
        assert(principal == 0 && auth.session_count() == 0);
        assert(auth.validate(true, true, token, 2, principal) == Result::Rejected);
        puts("[PASS] Loss of trusted UTC revokes active sessions");
    }
    {
        AuthPolicy auth;
        EntropyFixture entropy;
        Token token{};
        uint32_t principal = 99;
        assert(auth.configure(credential()));
        entropy.fail = true;
        assert(auth.login(true, true, 1, 0, &good, 1, random_fixture, &entropy, token) == Result::SessionUnavailable);
        assert(empty(token) && auth.session_count() == 0);
        entropy.fail = false;
        assert(auth.login(true, true, 1, 1, &good, 1, random_fixture, &entropy, token) == Result::Success);
        assert(auth.configure(credential(8)));
        assert(auth.validate(true, true, token, 2, principal) == Result::Rejected);
        assert(auth.session_count() == 0 && principal == 0);
        assert(!auth.configure(Credential{}));
        assert(!auth.configured());
        puts("[PASS] Entropy failure and credential replacement fail safely");
    }
    {
        AuthPolicy auth;
        EntropyFixture entropy;
        Token token{};
        uint32_t principal = 99;
        assert(auth.configure(credential()));
        assert(auth.login(true, true, 1, 100, &good, 1, random_fixture, &entropy, token) == Result::Success);
        assert(auth.validate(true, true, token, 99, principal) == Result::Unavailable);
        assert(!auth.configured() && auth.session_count() == 0 && principal == 0);
        puts("[PASS] Clock rollback disables authentication and revokes sessions");
    }
    {
        AuthPolicy auth;
        EntropyFixture entropy;
        Token token{};
        assert(auth.configure(credential()));
        const unsigned calls = verification_calls;
        assert(auth.login(true, true, 1, 1000, &bad, 1, random_fixture, &entropy, token) == Result::Rejected);
        assert(auth.login(true, true, 1, 999, &good, 1, random_fixture, &entropy, token) == Result::Unavailable);
        assert(verification_calls == calls + 1 && entropy.calls == 0);
        assert(!auth.configured());
        assert(!auth.configure(credential()));
        assert(auth.login(true, true, 1, 2000, &good, 1, random_fixture, &entropy, token) == Result::Unavailable);
        assert(empty(token));
        puts("[PASS] Failed login advances shared clock and rollback blocks reconfiguration");
    }
    {
        AuthPolicy auth;
        EntropyFixture entropy;
        Token token{};
        uint32_t principal = 99;
        assert(auth.configure(credential()));
        assert(auth.login(true, true, 1, 100, &good, 1, random_fixture, &entropy, token) == Result::Success);
        assert(auth.login(true, true, 2, 1000, &bad, 1, random_fixture, &entropy, token) == Result::Rejected);
        assert(auth.validate(true, true, token, 999, principal) == Result::Unavailable);
        assert(principal == 0 && auth.session_count() == 0);
        assert(!auth.configure(credential()));
        puts("[PASS] Shared clock detects rollback across authentication operations");
    }
    {
        AuthPolicy auth;
        EntropyFixture entropy;
        Token token{};
        uint32_t principal = 0;
        using Op = AuthAudit::Operation;
        using Outcome = AuthAudit::Outcome;
        assert(auth.configure(credential()));
        assert(auth.login(false, true, 9, 0, &good, 1, random_fixture, &entropy, token) == Result::Unavailable);
        assert(auth.login(true, true, 9, 1, &bad, 1, random_fixture, &entropy, token) == Result::Rejected);
        entropy.fail = true;
        assert(auth.login(true, true, 9, 2, &good, 1, random_fixture, &entropy, token) == Result::SessionUnavailable);
        entropy.fail = false;
        assert(auth.login(true, true, 9, 3, &good, 1, random_fixture, &entropy, token) == Result::Success);
        assert(auth.validate(true, true, token, 4, principal) == Result::Success);
        assert(auth.logout(true, true, token, 5) == Result::Success);
        assert(auth.validate(true, true, token, 6, principal) == Result::Rejected);
        assert(auth.validate(true, true, token, 5, principal) == Result::Unavailable);

        const Op operations[] = {Op::Login, Op::Login, Op::Login, Op::Login, Op::Validate, Op::Logout, Op::Validate, Op::Validate};
        const Outcome outcomes[] = {Outcome::Unavailable, Outcome::Rejected, Outcome::ResourceFailure, Outcome::Success, Outcome::Success, Outcome::Success, Outcome::Rejected, Outcome::ClockFailure};
        const uint32_t principals[] = {0, 0, 0, 7, 7, 7, 0, 0};
        const uint64_t timestamps[] = {0, 1, 2, 3, 4, 5, 6, 5};
        assert(auth.audit().count() == 8 && auth.audit().sequence() == 8);
        for (uint32_t i = 0; i < 8; ++i) {
            AuthAudit::Record record{};
            assert(auth.audit().read(i, record));
            assert(record.sequence == i + 1);
            assert(record.operation == operations[i]);
            assert(record.outcome == outcomes[i]);
            assert(record.principal == principals[i]);
            assert(record.monotonic_ms == timestamps[i]);
            assert(record.peer == (i < 4 ? 9u : 0u));
        }
        assert(!auth.configured() && auth.session_count() == 0);
        puts("[PASS] Authentication audit covers success, rejection, resource failure and rollback");
    }
    {
        AuthPolicy auth;
        EntropyFixture entropy;
        Token token{};
        assert(auth.configure(credential()));
        for (unsigned i = 0; i < LoginRateLimit::PeerLimit; ++i)
            assert(auth.login(true, true, 1, 0, &bad, 1, random_fixture, &entropy, token) == Result::Rejected);
        const unsigned calls = verification_calls;
        for (unsigned i = 0; i < AuthAudit::Capacity + 10; ++i)
            assert(auth.login(true, true, 1, 1, &good, 1, random_fixture, &entropy, token) == Result::RateLimited);
        assert(verification_calls == calls && entropy.calls == 0);
        assert(auth.audit().count() == AuthAudit::Capacity);
        assert(auth.audit().overwritten() == LoginRateLimit::PeerLimit + 10);
        AuthAudit::Record record{};
        for (uint32_t i = 0; i < AuthAudit::Capacity; ++i) {
            assert(auth.audit().read(i, record));
            assert(record.operation == AuthAudit::Operation::Login);
            assert(record.outcome == AuthAudit::Outcome::RateLimited);
            assert(record.principal == 0);
        }
        puts("[PASS] Rate-limited requests audited with bounded storage and explicit loss count");
    }
    {
        AuthPolicy auth;
        EntropyFixture entropy;
        Token token{};
        uint32_t principal = 99;
        using Op = AuthAudit::Operation;
        using Outcome = AuthAudit::Outcome;
        assert(auth.configure_audited(credential(), 100));
        assert(auth.login(true, true, 1, 101, &good, 1, random_fixture, &entropy, token) == Result::Success);
        assert(auth.configure_audited(credential(8), 102));
        assert(auth.session_count() == 0);
        assert(auth.validate(true, true, token, 103, principal) == Result::Rejected);
        assert(principal == 0);
        assert(!auth.configure_audited(Credential{}, 104));
        assert(!auth.configured());
        assert(auth.configure_audited(credential(), 105));
        assert(auth.disable_audited(106));
        assert(!auth.configured() && auth.session_count() == 0);
        assert(auth.audit().count() == 7);
        AuthAudit::Record record{};
        assert(auth.audit().read(0, record));
        assert(record.operation == Op::Reconfigure && record.outcome == Outcome::Success);
        assert(auth.audit().read(4, record));
        assert(record.operation == Op::Reconfigure && record.outcome == Outcome::Rejected);
        assert(record.principal == 0);
        assert(auth.audit().read(6, record));
        assert(record.operation == Op::Disable && record.outcome == Outcome::Success);
        puts("[PASS] Audited configuration replacement, invalid configuration and disable");
    }
    {
        AuthPolicy auth;
        assert(auth.configure_audited(credential(), 100));
        assert(!auth.disable_audited(99));
        assert(!auth.configured());
        assert(!auth.configure_audited(credential(), 200));
        assert(!auth.configure(credential()));
        AuthAudit::Record record{};
        assert(auth.audit().count() == 3);
        assert(auth.audit().read(1, record));
        assert(record.operation == AuthAudit::Operation::Disable);
        assert(record.outcome == AuthAudit::Outcome::ClockFailure);
        assert(auth.audit().read(2, record));
        assert(record.operation == AuthAudit::Operation::Reconfigure);
        assert(record.outcome == AuthAudit::Outcome::ClockFailure);
        puts("[PASS] Administrative clock rollback prevents subsequent configuration");
    }
    puts("Web auth policy: PASS 12/12");
    return 0;
}
