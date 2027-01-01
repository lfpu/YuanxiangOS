#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <wolfssl/wolfcrypt/settings.h>
#include <wolfssl/wolfcrypt/memory.h>
#include <wolfssl/wolfcrypt/random.h>
#include <wolfssl/ssl.h>
#include "../../apps/web_management/tls/bounded_heap.h"
#include "../../apps/web_management/tls/certificate_validity.h"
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
    using namespace YuanxiangOS::Web::TLS;
    namespace Calendar = YuanxiangOS::Platform::UtcCalendar;
    unsigned char der[2048]{};
    const auto bytes = static_cast<uint32_t>(read_fixture("build/phase73-tls/fixtures/server-cert.der", der, sizeof(der)));
    assert(wolfSSL_SetAllocators(allocate, release, resize) == 0);
    assert(wolfSSL_Init() == WOLFSSL_SUCCESS);
    const size_t baseline = heap.used();
    CertificateValidity validity{};
    assert(!validity.permits(true, 1));
    assert(read_certificate_validity(der, bytes, validity));
    uint64_t expected_before = 0, expected_after = 0;
    assert(Calendar::to_epoch({2026, 12, 29, 3, 12, 9}, expected_before));
    assert(Calendar::to_epoch({2027, 1, 5, 3, 12, 9}, expected_after));
    assert(validity.not_before == expected_before);
    assert(validity.not_after == expected_after);
    assert(heap.used() == baseline);
    puts("[PASS] Real DER validity matches independent OpenSSL inspection");

    assert(!validity.permits(false, expected_before));
    assert(!validity.permits(true, expected_before - 1));
    assert(validity.permits(true, expected_before));
    assert(validity.permits(true, expected_after));
    assert(!validity.permits(true, expected_after + 1));
    assert(!validity.permits(true, 0));
    assert(!validity.permits(true, UINT64_MAX));
    puts("[PASS] Trusted UTC and inclusive validity boundaries");

    CertificateValidity invalid{100, 99};
    assert(!invalid.permits(true, 100));
    invalid = {100, 100};
    assert(!invalid.permits(true, 100));
    invalid = {0, 100};
    assert(!invalid.permits(true, 1));
    puts("[PASS] Invalid validity windows rejected");

    assert(!read_certificate_validity(nullptr, bytes, validity));
    assert(!validity.not_before && !validity.not_after);
    assert(!read_certificate_validity(der, 0, validity));
    assert(!read_certificate_validity(der, 2049, validity));
    assert(!read_certificate_validity(der, bytes / 2, validity));
    der[0] ^= 0xff;
    assert(!read_certificate_validity(der, bytes, validity));
    der[0] ^= 0xff;
    assert(heap.used() == baseline);
    puts("[PASS] Malformed, truncated and oversized DER fail closed");

    for (unsigned round = 0; round < 100; ++round) {
        assert(read_certificate_validity(der, bytes, validity));
        assert(validity.not_before == expected_before);
        assert(validity.not_after == expected_after);
        assert(heap.used() == baseline);
    }
    puts("[PASS] 100 certificate parsing lifecycles");

    attempts = 0;
    assert(read_certificate_validity(der, bytes, validity));
    const size_t points = attempts;
    assert(points > 0 && points <= 256);
    size_t rejected = 0;
    for (size_t point = 1; point <= points; ++point) {
        attempts = 0;
        fail_at = point;
        const bool ok = read_certificate_validity(der, bytes, validity);
        fail_at = 0;
        if (!ok) {
            ++rejected;
            assert(!validity.not_before && !validity.not_after);
        }
        assert(heap.used() == baseline);
        assert(read_certificate_validity(der, bytes, validity));
        assert(heap.used() == baseline);
    }
    assert(rejected > 0);
    printf("[PASS] Allocation fault recovery: points=%zu rejected=%zu\n", points, rejected);
    assert(wolfSSL_Cleanup() == WOLFSSL_SUCCESS);
    assert(heap.used() == 0);
    printf("TLS certificate validity: PASS 6/6 heap remaining=%zu peak=%zu\n", heap.used(), heap.peak());
    return 0;
}
