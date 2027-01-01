#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <wolfssl/wolfcrypt/settings.h>
#include <wolfssl/wolfcrypt/memory.h>
#include <wolfssl/wolfcrypt/random.h>
#include <wolfssl/ssl.h>
#include "../../apps/web_management/tls/bounded_heap.h"

namespace {
YuanxiangOS::Web::TLS::BoundedHeap heap;
size_t attempts = 0;
size_t fail_at = 0;
size_t random_calls = 0;

bool reject_allocation() {
    ++attempts;
    return fail_at != 0 && attempts >= fail_at;
}

void* allocate(size_t bytes) {
    return reject_allocation() ? nullptr : heap.allocate(bytes);
}

void release(void* pointer) {
    assert(heap.release(pointer));
}

void* resize(void* pointer, size_t bytes) {
    if (bytes != 0 && reject_allocation()) return nullptr;
    return heap.resize(pointer, bytes);
}
}

/* Host-only negative entropy fixture. Never used in YuanxiangOS builds. */
extern "C" int yuanxiangos_tls_random(unsigned char* output, unsigned int size) {
    if (!size) return 0;
    ++random_calls;
    if (output) {
        volatile unsigned char* p = output;
        for (unsigned int i = 0; i < size; ++i) p[i] = 0;
    }
    return -1;
}

static long read_fixture(const char* path, unsigned char* buffer, size_t capacity) {
    FILE* file = fopen(path, "rb");
    assert(file != nullptr);
    const size_t length = fread(buffer, 1, capacity, file);
    assert(!ferror(file));
    assert(length > 0 && length < capacity && feof(file));
    assert(fclose(file) == 0);
    return static_cast<long>(length);
}

int main() {
    unsigned char certificate[2048] = {};
    unsigned char private_key[512] = {};
    const long certificate_size = read_fixture("build/phase73-tls/fixtures/server-cert.der", certificate, sizeof(certificate));
    const long private_key_size = read_fixture("build/phase73-tls/fixtures/server-key.der", private_key, sizeof(private_key));
    assert(wolfSSL_SetAllocators(allocate, release, resize) == 0);
    assert(wolfSSL_Init() == WOLFSSL_SUCCESS);
    const size_t baseline = heap.used();
    size_t successful_sessions = 0;
    for (unsigned int round = 0; round < 100; ++round) {
        WOLFSSL_METHOD* method = wolfTLSv1_3_server_method();
        assert(method != nullptr);
        WOLFSSL_CTX* ctx = wolfSSL_CTX_new(method);
        assert(ctx != nullptr);
        WOLFSSL* ssl = wolfSSL_new(ctx);
        /* A server without credentials must reject session creation. */
        assert(ssl == nullptr);
        wolfSSL_CTX_free(ctx);
        assert(heap.used() == baseline);
    }
    /* Test complete server credentials separately from missing credentials. */
    WOLFSSL_CTX* ctx = wolfSSL_CTX_new(wolfTLSv1_3_server_method());
    assert(ctx != nullptr);
    int ret = wolfSSL_CTX_use_certificate_buffer(ctx, certificate, certificate_size, WOLFSSL_FILETYPE_ASN1);
    printf("Certificate load result: %d\n", ret);
    assert(ret == WOLFSSL_SUCCESS);
    assert(wolfSSL_new(ctx) == nullptr);
    ret = wolfSSL_CTX_use_PrivateKey_buffer(ctx, private_key, private_key_size, WOLFSSL_FILETYPE_ASN1);
    printf("Private key load result: %d\n", ret);
    assert(ret == WOLFSSL_SUCCESS);
    ret = wolfSSL_CTX_check_private_key(ctx);
    printf("Private key match result: %d\n", ret);
    assert(ret == WOLFSSL_SUCCESS);
    const size_t credential_baseline = heap.used();
    for (unsigned int round = 0; round < 100; ++round) {
        WOLFSSL* ssl = wolfSSL_new(ctx);
        assert(ssl != nullptr);
        ++successful_sessions;
        wolfSSL_free(ssl);
        assert(heap.used() == credential_baseline);
    }
    assert(successful_sessions == 100);

    /* Measure allocation points in a successful session lifecycle. */
    attempts = 0;
    WOLFSSL* probe = wolfSSL_new(ctx);
    assert(probe != nullptr);
    const size_t session_allocations = attempts;
    wolfSSL_free(probe);
    assert(heap.used() == credential_baseline);
    assert(session_allocations > 0 && session_allocations <= 256);

    /* Persistent allocation failure from each observed allocation point. */
    size_t rejected_sessions = 0;
    for (size_t point = 1; point <= session_allocations; ++point) {
        attempts = 0;
        fail_at = point;
        WOLFSSL* candidate = wolfSSL_new(ctx);
        fail_at = 0;
        if (candidate) wolfSSL_free(candidate);
        else ++rejected_sessions;
        assert(heap.used() == credential_baseline);

        /* The same context must remain usable after allocation failure. */
        WOLFSSL* recovered = wolfSSL_new(ctx);
        assert(recovered != nullptr);
        wolfSSL_free(recovered);
        assert(heap.used() == credential_baseline);
    }
    assert(rejected_sessions > 0);
    printf("TLS session allocation faults: points=%zu rejected=%zu recovery=%zu\n", session_allocations, rejected_sessions, session_allocations);

    wolfSSL_CTX_free(ctx);
    assert(heap.used() == baseline);
    volatile unsigned char* clear = private_key;
    for (size_t i = 0; i < sizeof(private_key); ++i) clear[i] = 0;
    /* Exercise the real wolfCrypt RNG with an unavailable entropy source. */
    const size_t rng_baseline = heap.used();
    const size_t initial_random_calls = random_calls;
    for (unsigned int round = 0; round < 32; ++round) {
        WC_RNG rng = {};
        assert(wc_InitRng(&rng) == 0);
        unsigned char output[32];
        for (size_t i = 0; i < sizeof(output); ++i) output[i] = 0xa5;
        const size_t previous_calls = random_calls;
        const int rng_result = wc_RNG_GenerateBlock(&rng, output, sizeof(output));
        assert(rng_result != 0);
        assert(random_calls == previous_calls + 1);
        for (size_t i = 0; i < sizeof(output); ++i) assert(output[i] == 0);
        assert(wc_FreeRng(&rng) == 0);
        assert(heap.used() == rng_baseline);
    }
    assert(random_calls - initial_random_calls == 32);
    printf("TLS RNG failure propagation: rounds=32 rejected=32 callbacks=32 remaining=%zu\n", heap.used());
    assert(wolfSSL_Cleanup() == WOLFSSL_SUCCESS);
    assert(heap.used() == 0);
    printf("TLS lifecycle: rounds=100 sessions=%zu random_calls=%zu peak=%zu remaining=%zu\n", successful_sessions, random_calls, heap.peak(), heap.used());
    return 0;
}
