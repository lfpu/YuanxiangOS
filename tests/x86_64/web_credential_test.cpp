#include <assert.h>
#include <stdio.h>
/* Host clock implementation lives in a separate translation unit. */
extern "C" double web_test_cpu_ms(void);
#include "../../apps/web_management/credential.h"
#include "../../apps/web_management/auth_policy.h"
#include "../../apps/web_management/tls/bounded_heap.h"
#include <wolfssl/wolfcrypt/settings.h>
#include <wolfssl/wolfcrypt/memory.h>

using namespace YuanxiangOS::Web;

namespace {
TLS::BoundedHeap heap;
bool fail_allocations = false;
void* allocate(size_t bytes) { return fail_allocations ? nullptr : heap.allocate(bytes); }
void release(void* pointer) { assert(heap.release(pointer)); }
void* resize(void* pointer, size_t bytes) {
    return fail_allocations && bytes != 0 ? nullptr : heap.resize(pointer, bytes);
}
}

int main() {
    assert(wolfSSL_SetAllocators(allocate, release, resize) == 0);
    Credential credential{};
    credential.version = Credential::Version;
    credential.principal = 1;
    credential.iterations = Credential::Iterations;
    for (size_t i = 0; i < sizeof(credential.salt); ++i)
        credential.salt[i] = static_cast<uint8_t>(i + 1);
    // Independent Python hashlib reference vector. Test only.
    const uint8_t expected[32] = {
        0x45,0xfc,0x4e,0x7e,0x28,0xa6,0xb8,0xb3,
        0x9d,0x6f,0x0a,0x6a,0xf0,0x46,0x51,0xfe,
        0x7f,0x05,0x1a,0xf7,0x14,0xce,0x1e,0x1c,
        0xb1,0xfb,0x11,0x01,0x60,0x4e,0xc6,0x34
    };
    for (size_t i = 0; i < sizeof(expected); ++i) credential.verifier[i] = expected[i];
    uint8_t password[16];
    for (size_t i = 0; i < sizeof(password); ++i) password[i] = static_cast<uint8_t>(i + 1);

    const double start = web_test_cpu_ms();
    assert(verify_password(credential, password, sizeof(password)));
    const double end = web_test_cpu_ms();
    assert(start >= 0.0 && end >= start);
    const double milliseconds = end - start;
    assert(heap.used() == 0);
    printf("[PASS] Independent PBKDF2 vector, CPU time=%.2f ms\n", milliseconds);

    password[15] ^= 1;
    assert(!verify_password(credential, password, sizeof(password)));
    password[15] ^= 1;
    assert(heap.used() == 0);
    puts("[PASS] Incorrect password rejected");

    assert(!verify_password(credential, nullptr, sizeof(password)));
    assert(!verify_password(credential, password, 0));
    assert(!verify_password(credential, password, Credential::MaxPasswordBytes + 1));
    puts("[PASS] Invalid password lengths and pointers rejected");

    Credential invalid = credential;
    invalid.version = 0;
    assert(!verify_password(invalid, password, sizeof(password)));
    invalid = credential;
    invalid.principal = 0;
    assert(!verify_password(invalid, password, sizeof(password)));
    invalid = credential;
    invalid.iterations = 1;
    assert(!verify_password(invalid, password, sizeof(password)));
    invalid.iterations = UINT32_MAX;
    assert(!verify_password(invalid, password, sizeof(password)));
    invalid = credential;
    secure_clear(invalid.salt, sizeof(invalid.salt));
    assert(!verify_password(invalid, password, sizeof(password)));
    invalid = credential;
    secure_clear(invalid.verifier, sizeof(invalid.verifier));
    assert(!verify_password(invalid, password, sizeof(password)));
    puts("[PASS] Invalid credential configuration rejected");

    fail_allocations = true;
    assert(!verify_password(credential, password, sizeof(password)));
    fail_allocations = false;
    assert(heap.used() == 0);
    assert(verify_password(credential, password, sizeof(password)));
    assert(heap.used() == 0);
    puts("[PASS] Allocation failure rejected and subsequent verification recovered");

    {
        // Deterministic entropy fixture for host integration testing only.
        const auto test_random = [](void* context, uint8_t* output, size_t bytes) -> bool {
            auto& calls = *static_cast<unsigned*>(context);
            ++calls;
            for (size_t i = 0; i < bytes; ++i)
                output[i] = static_cast<uint8_t>(calls + i);
            return true;
        };
        AuthPolicy auth;
        SessionTable::Token token{};
        unsigned calls = 0;
        uint32_t principal = 99;
        using Result = AuthPolicy::Result;
        assert(auth.configure(credential));
        assert(auth.login(false, true, 1, 0, password, sizeof(password), test_random, &calls, token) == Result::Unavailable);
        assert(auth.login(true, false, 1, 0, password, sizeof(password), test_random, &calls, token) == Result::Unavailable);
        assert(calls == 0 && auth.session_count() == 0);

        password[15] ^= 1;
        assert(auth.login(true, true, 1, 1, password, sizeof(password), test_random, &calls, token) == Result::Rejected);
        password[15] ^= 1;
        assert(calls == 0 && auth.session_count() == 0);
        assert(!nonzero(token.bytes, sizeof(token.bytes)));

        fail_allocations = true;
        assert(auth.login(true, true, 1, 2, password, sizeof(password), test_random, &calls, token) == Result::Rejected);
        fail_allocations = false;
        assert(calls == 0 && auth.session_count() == 0 && heap.used() == 0);

        assert(auth.login(true, true, 1, 3, password, sizeof(password), test_random, &calls, token) == Result::Success);
        assert(calls == 1 && auth.session_count() == 1);
        assert(auth.validate(true, true, token, 4, principal) == Result::Success);
        assert(principal == credential.principal);
        assert(auth.logout(true, true, token, 5) == Result::Success);
        assert(auth.validate(true, true, token, 6, principal) == Result::Rejected);
        assert(principal == 0 && auth.session_count() == 0);
        assert(heap.used() == 0);
        secure_clear(&token, sizeof(token));
        puts("[PASS] Real PBKDF2 authentication, session issuance, failure recovery and logout");
    }

    secure_clear(password, sizeof(password));
    secure_clear(&credential, sizeof(credential));
    secure_clear(&invalid, sizeof(invalid));
    printf("Web credential and authentication integration: PASS 6/6 peak=%zu remaining=%zu\n", heap.peak(), heap.used());
    return 0;
}
