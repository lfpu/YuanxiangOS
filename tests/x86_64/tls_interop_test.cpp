#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <sys/socket.h>
#include <sys/random.h>
#include <unistd.h>
#include "../../apps/web_management/tls/connection_driver.h"
#include "../../apps/web_management/tls/bounded_heap.h"
#include "../../apps/web_management/tls/wait_policy.h"

using namespace YuanxiangOS::Web::TLS;
namespace ABI = YuanxiangOS::UserABI;
using Result = Connection::Result;

namespace {
BoundedHeap heap;
void* allocate(size_t bytes) { return heap.allocate(bytes); }
void release(void* pointer) { assert(heap.release(pointer)); }
void* resize(void* pointer, size_t bytes) { return heap.resize(pointer, bytes); }
}

// Host-only entropy provider. Never linked into YuanxiangOS images.
extern "C" int yuanxiangos_tls_random(unsigned char* output, unsigned int size) {
    if (!size) return 0;
    if (!output) return -1;
    unsigned int offset = 0;
    while (offset < size) {
        const ssize_t count = getrandom(output + offset, size - offset, 0);
        if (count > 0) { offset += static_cast<unsigned int>(count); continue; }
        if (count < 0 && errno == EINTR) continue;
        volatile unsigned char* p = output;
        for (unsigned int i = 0; i < size; ++i) p[i] = 0;
        return -1;
    }
    return 0;
}

static int32_t transport_error() {
    if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)
        return ABI::WouldBlock;
    return ABI::Network::ConnectionFailed;
}

static int32_t transport_read(void* context, char* buffer, uint32_t size) {
    const int fd = *static_cast<int*>(context);
    const ssize_t result = recv(fd, buffer, size, MSG_DONTWAIT);
    return result < 0 ? transport_error() : static_cast<int32_t>(result);
}

static int32_t transport_write(void* context, const char* buffer, uint32_t size) {
    const int fd = *static_cast<int*>(context);
    const ssize_t result = send(fd, buffer, size, MSG_DONTWAIT | MSG_NOSIGNAL);
    return result < 0 ? transport_error() : static_cast<int32_t>(result);
}

static long read_fixture(const char* path, unsigned char* buffer, size_t capacity) {
    FILE* file = fopen(path, "rb");
    assert(file);
    const size_t length = fread(buffer, 1, capacity, file);
    assert(!ferror(file) && length > 0 && length < capacity && feof(file));
    assert(fclose(file) == 0);
    return static_cast<long>(length);
}

#include <wolfssl/wolfcrypt/memory.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>

extern "C" uint32_t yuanxiangos_tls_host_monotonic_ticks(void);

static uint32_t ticks(void*) {
    return yuanxiangos_tls_host_monotonic_ticks();
}

static int32_t wait_event(void* context, uint32_t mask, uint32_t timeout) {
    namespace N = ABI::Network;
    struct pollfd p{};
    p.fd = *static_cast<int*>(context);
    p.events = mask == N::Readable ? POLLIN : POLLOUT;
    const int result = poll(&p, 1, static_cast<int>(timeout));
    if (result < 0) return -1;
    if (result == 0) return 0;
    if (p.revents & (POLLERR | POLLNVAL)) return -1;
    int32_t events = 0;
    if (p.revents & POLLIN) events |= N::Readable;
    if (p.revents & POLLOUT) events |= N::Writable;
    if (p.revents & POLLHUP) events |= N::Disconnected;
    return events;
}

static bool handshake(Connection& connection, const WaitPolicy& wait) {
    ConnectionDriver driver(connection, wait, ticks, nullptr);
    return driver.handshake(10000);
}

static bool exchange(Connection& connection, const WaitPolicy& wait) {
    ConnectionDriver driver(connection, wait, ticks, nullptr);
    const char expected[] = "yuanxiangos-tls-ping";
    const char response[] = "yuanxiangos-tls-pong";
    char input[sizeof(expected) - 1]{};
    uint32_t offset = 0;
    const auto limit = driver.deadline(5000);
    while (offset < sizeof(input)) {
        uint32_t received = 0;
        if (!driver.read(input + offset, sizeof(input) - offset, received, limit)) return false;
        if (!received || received > sizeof(input) - offset) return false;
        offset += received;
    }
    if (memcmp(input, expected, sizeof(input)) != 0) return false;
    return driver.write(response, sizeof(response) - 1, limit);
}

static bool close_tls(Connection& connection, const WaitPolicy& wait, uint32_t timeout) {
    ConnectionDriver driver(connection, wait, ticks, nullptr);
    const bool result = driver.finish(timeout);
    assert(driver.failed() == !result);
    return result;
}

int main(int argc, char** argv) {
    assert(argc == 4);
    int fd = atoi(argv[1]);
    assert(fd >= 3);
    const bool expect_success = strcmp(argv[2], "normal") == 0;
    const bool expect_timeout = strcmp(argv[2], "timeout") == 0;
    const bool expect_handshake_failure = strcmp(argv[2], "bad-handshake") == 0;
    const int close_budget = atoi(argv[3]);
    assert(close_budget > 0 && close_budget <= 10000);
    unsigned char certificate[2048]{};
    unsigned char private_key[512]{};
    const long cert_size = read_fixture("build/phase73-tls/fixtures/server-cert.der", certificate, sizeof(certificate));
    const long key_size = read_fixture("build/phase73-tls/fixtures/server-key.der", private_key, sizeof(private_key));
    assert(wolfSSL_SetAllocators(allocate, release, resize) == 0);
    assert(wolfSSL_Init() == WOLFSSL_SUCCESS);
    WOLFSSL_CTX* ctx = wolfSSL_CTX_new(wolfTLSv1_3_server_method());
    assert(ctx);
    assert(wolfSSL_CTX_set_cipher_list(ctx, "TLS13-AES128-GCM-SHA256") == WOLFSSL_SUCCESS);
    assert(wolfSSL_CTX_use_certificate_buffer(ctx, certificate, cert_size, WOLFSSL_FILETYPE_ASN1) == WOLFSSL_SUCCESS);
    assert(wolfSSL_CTX_use_PrivateKey_buffer(ctx, private_key, key_size, WOLFSSL_FILETYPE_ASN1) == WOLFSSL_SUCCESS);
    assert(IoAdapter::configure(ctx));
    WOLFSSL* ssl = wolfSSL_new(ctx);
    assert(ssl);
    IoAdapter adapter({transport_read, transport_write}, &fd);
    assert(adapter.bind(ssl));
    WaitPolicy wait({ticks, wait_event}, &fd);
    Connection connection(ssl);
    const bool connected = handshake(connection, wait);
    assert(connected != expect_handshake_failure);
    if (connected) {
        assert(exchange(connection, wait));
        const uint32_t started = ticks(nullptr);
        const bool closed = close_tls(connection, wait, static_cast<uint32_t>(close_budget));
        const uint32_t elapsed = ticks(nullptr) - started;
        assert(closed == expect_success);
        if (!expect_success) assert(connection.state() != Connection::State::Closed);
        if (expect_timeout) {
            assert(elapsed >= static_cast<uint32_t>(close_budget));
            assert(elapsed < static_cast<uint32_t>(close_budget) + 1000);
        }
        printf("[PASS] handshake + exchange; close=%s elapsed=%u ms\n", closed ? "authenticated" : "rejected", elapsed);
    } else {
        puts("[PASS] Invalid handshake rejected");
    }
    wolfSSL_free(ssl);
    wolfSSL_CTX_free(ctx);
    assert(wolfSSL_Cleanup() == WOLFSSL_SUCCESS);
    assert(heap.used() == 0);
    close(fd);
    puts("[PASS] TLS resources reclaimed; heap remaining=0");
    return 0;
}
