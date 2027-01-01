#include <assert.h>
#include <stdio.h>
#include "../../apps/web_management/rate_limit.h"

using Limit = YuanxiangOS::Web::LoginRateLimit;
using Result = Limit::Result;

int main() {
    {
        Limit limit;
        for (unsigned i = 0; i < Limit::PeerLimit; ++i)
            assert(limit.admit(1, 1000) == Result::Allowed);
        assert(limit.admit(1, 1000) == Result::PeerLimited);
        assert(limit.admit(1, 60999) == Result::PeerLimited);
        assert(limit.admit(1, 61000) == Result::Allowed);
        puts("[PASS] Per-peer quota and exact expiry boundary");
    }
    {
        Limit limit;
        for (unsigned i = 0; i < Limit::GlobalLimit; ++i)
            assert(limit.admit(i + 1, 0) == Result::Allowed);
        assert(limit.admit(100, 59999) == Result::GlobalLimited);
        assert(limit.admit(100, 60000) == Result::Allowed);
        puts("[PASS] Distributed attempts share global quota");
    }
    {
        Limit limit;
        for (unsigned i = 0; i < Limit::PeerLimit; ++i)
            assert(limit.admit(1, 0) == Result::Allowed);
        for (unsigned i = 0; i < 1000; ++i)
            assert(limit.admit(1, 1) == Result::PeerLimited);
        for (unsigned i = 0; i < Limit::GlobalLimit - Limit::PeerLimit; ++i)
            assert(limit.admit(i + 2, 2) == Result::Allowed);
        assert(limit.admit(1000, 2) == Result::GlobalLimited);
        puts("[PASS] Rejected peer requests do not consume admission quota");
    }
    {
        Limit limit;
        assert(limit.admit(1, 0) == Result::Allowed);
        for (unsigned i = 0; i < Limit::GlobalLimit - 1; ++i)
            assert(limit.admit(i + 2, 59000) == Result::Allowed);
        for (unsigned i = 0; i < Limit::Capacity - Limit::GlobalLimit + 1; ++i)
            assert(limit.admit(i + 100, 60000) == Result::Allowed);
        assert(limit.admit(1000, 60000) == Result::CapacityExceeded);
        assert(limit.admit(2, 60000) == Result::Allowed);
        assert(limit.admit(1000, 119000) == Result::Allowed);
        puts("[PASS] Capacity exhaustion rejects new peers without evicting active entries");
    }
    {
        Limit limit;
        assert(limit.admit(1, 100) == Result::Allowed);
        assert(limit.admit(1, 99) == Result::InvalidClock);
        assert(limit.admit(2, 100000) == Result::InvalidClock);
        puts("[PASS] Clock rollback permanently closes admission");
    }
    {
        Limit limit;
        assert(limit.admit(0, UINT64_MAX - 60000) == Result::Allowed);
        assert(limit.admit(UINT32_MAX, UINT64_MAX) == Result::Allowed);
        assert(limit.admit(0, UINT64_MAX) == Result::Allowed);
        assert(limit.admit(0, 0) == Result::InvalidClock);
        puts("[PASS] Timestamp and peer identifier boundaries");
    }
    puts("Web login rate limit: PASS 6/6");
    return 0;
}
