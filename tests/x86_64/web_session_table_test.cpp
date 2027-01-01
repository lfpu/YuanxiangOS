#include <assert.h>
#include <stdio.h>
#include "../../apps/web_management/session_table.h"

using Table = YuanxiangOS::Web::SessionTable;
using Token = Table::Token;
using Result = Table::Result;

struct Fixture {
    uint8_t next = 1;
    bool fail = false;
    bool zero = false;
    bool repeat = false;
    unsigned calls = 0;
};

// Deterministic test fixture only. Never used as a production entropy source.
static bool random_fixture(void* context, uint8_t* output, size_t bytes) {
    auto& f = *static_cast<Fixture*>(context);
    ++f.calls;
    assert(bytes == Table::TokenBytes);
    for (size_t i = 0; i < bytes; ++i)
        output[i] = f.zero ? 0 : static_cast<uint8_t>(f.next + i);
    if (!f.repeat) ++f.next;
    return !f.fail;
}

static bool empty(const Token& token) {
    for (auto byte : token.bytes) if (byte) return false;
    return true;
}

int main() {
    {
        Table table;
        Fixture f;
        Token token{};
        uint32_t principal = 99;
        assert(table.issue(0, 0, random_fixture, &f, token) == Result::InvalidArgument);
        assert(f.calls == 0 && table.count() == 0);
        assert(table.issue(7, 0, nullptr, nullptr, token) == Result::InvalidArgument);
        assert(table.issue(7, 0, random_fixture, &f, token) == Result::Success);
        assert(!empty(token) && table.count() == 1);
        assert(table.validate(token, 1, principal) == Result::Success && principal == 7);
        for (size_t i = 0; i < Table::TokenBytes; ++i) {
            Token wrong = token;
            wrong.bytes[i] ^= 1;
            assert(table.validate(wrong, 2, principal) == Result::Unauthorized);
            assert(principal == 0);
        }
        assert(table.revoke(token, 3) == Result::Success);
        assert(table.validate(token, 3, principal) == Result::Unauthorized);
        assert(principal == 0 && table.count() == 0);
        puts("[PASS] Issuance, identity binding, token rejection and logout");
    }
    {
        Table table;
        Fixture f;
        Token token{};
        uint32_t principal = 0;
        assert(table.issue(1, 1000, random_fixture, &f, token) == Result::Success);
        assert(table.validate(token, 1000 + Table::IdleMs - 1, principal) == Result::Success);
        assert(table.validate(token, 1000 + 2 * Table::IdleMs - 1, principal) == Result::Unauthorized);
        assert(table.count() == 0 && principal == 0);
        puts("[PASS] Idle timeout and exact expiration boundary");
    }
    {
        Table table;
        Fixture f;
        Token token{};
        uint32_t principal = 0;
        assert(table.issue(1, 0, random_fixture, &f, token) == Result::Success);
        for (uint64_t now = Table::IdleMs / 2; now < Table::LifetimeMs; now += Table::IdleMs / 2)
            assert(table.validate(token, now, principal) == Result::Success);
        assert(table.validate(token, Table::LifetimeMs - 1, principal) == Result::Success);
        assert(table.validate(token, Table::LifetimeMs, principal) == Result::Unauthorized);
        assert(table.count() == 0);
        puts("[PASS] Absolute lifetime cannot be extended by activity");
    }
    {
        Table table;
        Fixture f;
        Token tokens[Table::Capacity]{};
        for (size_t i = 0; i < Table::Capacity; ++i)
            assert(table.issue(static_cast<uint32_t>(i + 1), 0, random_fixture, &f, tokens[i]) == Result::Success);
        Token extra = tokens[0];
        const unsigned calls = f.calls;
        assert(table.issue(100, 1, random_fixture, &f, extra) == Result::Full);
        assert(empty(extra) && f.calls == calls);
        uint32_t principal = 0;
        assert(table.validate(tokens[0], 1, principal) == Result::Success && principal == 1);
        assert(table.revoke(tokens[0], 2) == Result::Success);
        assert(table.issue(100, 2, random_fixture, &f, extra) == Result::Success);
        assert(table.count() == Table::Capacity);
        assert(table.validate(tokens[0], 2, principal) == Result::Unauthorized);
        table.revoke_all();
        assert(table.count() == 0);
        puts("[PASS] Capacity exhaustion without active-session eviction");
    }
    {
        Table table;
        Fixture f;
        Token token{};
        f.fail = true;
        assert(table.issue(1, 0, random_fixture, &f, token) == Result::EntropyFailure);
        assert(empty(token) && table.count() == 0);
        f.fail = false;
        f.zero = true;
        assert(table.issue(1, 1, random_fixture, &f, token) == Result::EntropyFailure);
        assert(empty(token) && table.count() == 0);
        f.zero = false;
        f.repeat = true;
        assert(table.issue(1, 2, random_fixture, &f, token) == Result::Success);
        Token duplicate{};
        assert(table.issue(2, 2, random_fixture, &f, duplicate) == Result::EntropyFailure);
        assert(empty(duplicate) && table.count() == 1);
        uint32_t principal = 0;
        assert(table.validate(token, 2, principal) == Result::Success && principal == 1);
        puts("[PASS] Failed entropy, all-zero tokens and duplicate tokens rejected");
    }
    {
        Table table;
        Fixture f;
        Token first{}, second{}, other{};
        assert(table.issue(1, 0, random_fixture, &f, first) == Result::Success);
        assert(table.issue(1, 0, random_fixture, &f, second) == Result::Success);
        assert(table.issue(2, 0, random_fixture, &f, other) == Result::Success);
        table.revoke_principal(1);
        uint32_t principal = 0;
        assert(table.validate(first, 1, principal) == Result::Unauthorized);
        assert(table.validate(second, 1, principal) == Result::Unauthorized);
        assert(table.validate(other, 1, principal) == Result::Success && principal == 2);
        assert(table.count() == 1);
        puts("[PASS] Principal-wide revocation preserves unrelated sessions");
    }
    {
        Table table;
        Fixture f;
        Token token{};
        assert(table.issue(1, 100, random_fixture, &f, token) == Result::Success);
        uint32_t principal = 99;
        assert(table.validate(token, 99, principal) == Result::InvalidClock);
        assert(principal == 0 && table.count() == 0);
        assert(table.issue(1, 200, random_fixture, &f, token) == Result::InvalidClock);
        assert(empty(token));
        puts("[PASS] Clock rollback revokes sessions and prevents reissuance");
    }
    {
        Table table;
        Fixture f;
        Token token{};
        assert(table.issue(1, UINT64_MAX - Table::IdleMs, random_fixture, &f, token) == Result::Success);
        uint32_t principal = 0;
        assert(table.validate(token, UINT64_MAX, principal) == Result::Unauthorized);
        assert(table.count() == 0);
        puts("[PASS] Timestamp overflow boundary");
    }
    {
        Table table;
        Fixture f;
        Token token{};
        uint32_t principal = 99;
        assert(table.issue(7, 0, random_fixture, &f, token) == Result::Success);
        assert(table.stage_confirmation(token, 100) == Result::Success);
        assert(table.validate(token, 101, principal) == Result::Unauthorized && principal == 0);
        assert(table.stage_confirmation(token, 102) == Result::Unauthorized);
        Token wrong = token;
        wrong.bytes[0] ^= 1;
        assert(table.confirm(wrong, 103, principal) == Result::Unauthorized && principal == 0);
        assert(table.confirm(token, 104, principal) == Result::Success && principal == 7);
        assert(table.confirm(token, 105, principal) == Result::Success && principal == 7);
        assert(table.validate(token, 106, principal) == Result::Success && principal == 7);
        assert(table.revoke(token, 107) == Result::Success);
        assert(table.confirm(token, 108, principal) == Result::Unauthorized);
        puts("[PASS] Pending session cannot authorize access before explicit token confirmation");
    }
    {
        Table table;
        Fixture f;
        Token token{};
        uint32_t principal = 99;
        assert(table.issue(7, 0, random_fixture, &f, token) == Result::Success);
        assert(table.stage_confirmation(token, 100) == Result::Success);
        assert(table.validate(token, 100 + Table::ConfirmationMs - 1, principal) == Result::Unauthorized);
        assert(table.confirm(token, 100 + Table::ConfirmationMs, principal) == Result::Unauthorized);
        assert(table.count() == 0 && principal == 0);
        assert(table.issue(7, 20000, random_fixture, &f, token) == Result::Success);
        assert(table.stage_confirmation(token, 20000) == Result::Success);
        assert(table.revoke(token, 20001) == Result::Success);
        assert(table.confirm(token, 20002, principal) == Result::Unauthorized);
        assert(table.count() == 0);
        puts("[PASS] Exact confirmation deadline and pending-session revocation");
    }
    puts("Web session table: PASS 10/10");
    return 0;
}
