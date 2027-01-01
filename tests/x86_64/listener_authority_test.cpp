#include "../../kernel/net/lwip_port/listener_authority.h"
#include <cassert>
#include <cstdio>

using YuanxiangOS::Net::Sockets::ListenerAuthority;

int main() {
    ListenerAuthority authority;
    assert(authority.count() == 0);
    assert(!authority.has_owner(0));
    assert(!authority.has_owner(100));
    assert(!authority.grant(0, 2222));
    assert(!authority.grant(100, 0));
    assert(!authority.permits(0, 0));
    assert(!authority.permits(100, 2222));
    assert(authority.grant(100, 2222));
    assert(authority.grant(100, 2222));
    assert(authority.count() == 1);
    assert(!authority.grant(100, 8080));
    assert(!authority.grant(200, 2222));
    assert(authority.grant(200, 8080));
    assert(authority.count() == 2);
    assert(authority.has_owner(100));
    assert(authority.has_owner(200));
    assert(!authority.has_owner(300));
    assert(authority.permits(100, 2222));
    assert(authority.permits(200, 8080));
    assert(!authority.permits(100, 8080));
    assert(!authority.permits(200, 2222));
    assert(!authority.permits(300, 8080));
    assert(!authority.grant(300, 18082));
    authority.release(0);
    authority.release(300);
    assert(authority.count() == 2);
    authority.release(200);
    assert(!authority.has_owner(200));
    assert(authority.has_owner(100));
    assert(!authority.permits(200, 8080));
    assert(authority.permits(100, 2222));
    assert(authority.count() == 1);
    assert(authority.grant(201, 8080));
    assert(!authority.permits(200, 8080));
    assert(authority.permits(201, 8080));
    authority.release(200);
    assert(authority.permits(201, 8080));
    authority.release(100);
    assert(!authority.permits(100, 2222));
    assert(authority.permits(201, 8080));
    assert(authority.grant(101, 2222));
    authority.release(101);
    authority.release(201);
    assert(authority.count() == 0);
    std::puts("PASS: bounded independent listener grants, exclusive port ownership, capacity, cross-owner rejection and isolated reclamation");
}
