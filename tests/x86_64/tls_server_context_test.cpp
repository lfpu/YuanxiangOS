#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <wolfssl/wolfcrypt/settings.h>
#include <wolfssl/wolfcrypt/memory.h>
#include <wolfssl/wolfcrypt/random.h>
#include <wolfssl/ssl.h>
#include "../../apps/web_management/tls/bounded_heap.h"
#include "../../apps/web_management/tls/server_context.h"
#include "../../kernel/platform/utc_calendar.h"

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
    namespace C = YuanxiangOS::WebConfiguration;
    using YuanxiangOS::Web::TLS::ServerContext;
    static C::Configuration config{};
    config.version = C::Version;
    config.port = C::Port;
    config.principal = 7;
    config.iterations = C::PasswordIterations;
    config.salt[0] = 1;
    config.verifier[0] = 2;
    config.certificate_bytes = static_cast<uint32_t>(read_fixture("build/phase73-tls/fixtures/server-cert.der", config.certificate, sizeof(config.certificate)));
    config.private_key_bytes = static_cast<uint32_t>(read_fixture("build/phase73-tls/fixtures/server-key.der", config.private_key, sizeof(config.private_key)));
    assert(C::valid(config));
    assert(wolfSSL_SetAllocators(allocate, release, resize) == 0);
    assert(wolfSSL_Init() == WOLFSSL_SUCCESS);
    const size_t baseline = heap.used();
    ServerContext context;
    uint64_t epoch = 0, expiry = 0;
    assert(YuanxiangOS::Platform::UtcCalendar::to_epoch({2026, 12, 30, 0, 0, 0}, epoch));
    assert(YuanxiangOS::Platform::UtcCalendar::to_epoch({2027, 1, 5, 3, 12, 9}, expiry));

    assert(!context.ready() && !context.create_connection(true, epoch));
    assert(!context.configure(config, false, epoch));
    assert(!context.ready() && heap.used() == baseline);
    puts("[PASS] Default closed and untrusted UTC rejected");

    static C::Configuration invalid{};
    invalid = config;
    invalid.version++;
    assert(!context.configure(invalid, true, epoch));
    assert(!context.ready() && heap.used() == baseline);
    invalid = config;
    invalid.certificate[0] ^= 0xff;
    assert(!context.configure(invalid, true, epoch));
    assert(!context.ready() && heap.used() == baseline);
    invalid = config;
    invalid.private_key[0] ^= 0xff;
    assert(!context.configure(invalid, true, epoch));
    assert(!context.ready() && heap.used() == baseline);
    C::clear(invalid);
    puts("[PASS] Invalid configuration and malformed DER rejected");

    invalid = config;
    for (auto& byte : invalid.private_key) byte = 0;
    invalid.private_key_bytes = static_cast<uint32_t>(read_fixture(
        "build/phase73-web-host/mismatched-key.der", invalid.private_key,
        sizeof(invalid.private_key)));
    assert(C::valid(invalid));
    assert(context.configure(config, true, epoch));
    assert(!context.configure(invalid, true, epoch));
    assert(!context.ready() && !context.create_connection(true, epoch));
    assert(heap.used() == baseline);
    C::clear(invalid);
    puts("[PASS] Different valid ECC private key rejected; previous context cleared");

    for (unsigned round = 0; round < 100; ++round) {
        assert(context.configure(config, true, epoch));
        assert(context.ready());
        WOLFSSL* ssl = context.create_connection(true, epoch);
        assert(ssl);
        wolfSSL_free(ssl);
        context.clear();
        context.clear();
        assert(!context.ready() && heap.used() == baseline);
    }
    puts("[PASS] 100 context and connection lifecycles");

    assert(context.configure(config, true, epoch));
    assert(!context.configure(config, false, epoch));
    assert(!context.ready() && !context.create_connection(true, epoch));
    assert(heap.used() == baseline);
    puts("[PASS] Loss of trusted UTC destroys previous context");

    assert(!context.configure(config, true, expiry + 1));
    assert(!context.ready() && heap.used() == baseline);
    assert(!context.configure(config, true, 1));
    assert(!context.ready() && heap.used() == baseline);
    assert(context.configure(config, true, epoch));
    assert(context.permits(true, expiry));
    assert(!context.permits(false, epoch));
    assert(!context.create_connection(false, epoch));
    assert(!context.create_connection(true, expiry + 1));
    assert(!context.create_connection(true, 1));
    context.clear();
    assert(heap.used() == baseline);
    puts("[PASS] Startup and per-connection certificate validity gates");

    attempts = 0;
    assert(context.configure(config, true, epoch));
    const size_t points = attempts;
    context.clear();
    assert(points > 0 && points <= 256);
    size_t rejected = 0;
    for (size_t point = 1; point <= points; ++point) {
        attempts = 0;
        fail_at = point;
        const bool configured = context.configure(config, true, epoch);
        fail_at = 0;
        if (!configured) {
            ++rejected;
            assert(!context.ready() && !context.create_connection(true, epoch));
        }
        context.clear();
        assert(heap.used() == baseline);
        assert(context.configure(config, true, epoch));
        context.clear();
        assert(heap.used() == baseline);
    }
    assert(rejected > 0);
    printf("[PASS] Allocation failure recovery: points=%zu rejected=%zu\n", points, rejected);

    C::clear(config);
    assert(!C::nonzero(reinterpret_cast<const uint8_t*>(&config), sizeof(config)));
    assert(wolfSSL_Cleanup() == WOLFSSL_SUCCESS);
    assert(heap.used() == 0);
    printf("[PASS] Secret staging cleared, heap remaining=%zu peak=%zu\n", heap.used(), heap.peak());
    puts("TLS server context: PASS 8/8");
    return 0;
}
