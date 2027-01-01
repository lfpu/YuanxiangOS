#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <sys/socket.h>
#include <sys/random.h>
#include <unistd.h>
#include "../../apps/web_management/tls/connection_driver.h"
#include "../../apps/web_management/tls/bounded_heap.h"
#include "../../apps/web_management/tls/wait_policy.h"
#include <new>
#include "../../apps/web_management/tls/request_driver.h"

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

// Host-only authentication fixture. Real PBKDF2 is independently tested.
bool YuanxiangOS::Web::verify_password(const Credential& credential,
                                  const uint8_t* password, size_t bytes) {
    return valid_credential(credential) && password && bytes == 1 && password[0] == 'x';
}

static bool observe_time(void*, bool& trusted_utc, uint64_t& monotonic_ms) {
    trusted_utc = true;
    monotonic_ms = ticks(nullptr);
    return true;
}

static YuanxiangOS::Web::SessionTable::Token issued_token{};

static bool session_entropy(void*, uint8_t* output, size_t bytes) {
    if (yuanxiangos_tls_random(output, static_cast<unsigned int>(bytes)) != 0) return false;
    if (bytes != sizeof(issued_token.bytes)) return false;
    for (size_t i = 0; i < bytes; ++i) issued_token.bytes[i] = output[i];
    return true;
}

int main(int argc, char** argv) {
    assert(argc == 4);
    int fd = atoi(argv[1]);
    assert(fd >= 3);
    const bool expect_success = strcmp(argv[2], "normal") == 0 ||
                                strcmp(argv[2], "server-first") == 0;
    const bool allow_confirmation = strncmp(argv[2], "confirm-", 8) == 0;
    const bool expect_pending = strcmp(argv[2], "confirm-eof") == 0;
    assert(atoi(argv[3]) > 0);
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
    using namespace YuanxiangOS::Web;
    ConnectionDriver driver(connection, wait, ticks, nullptr);
    AuthPolicy auth;
    Credential credential{};
    credential.version = Credential::Version;
    credential.principal = 7;
    credential.iterations = Credential::Iterations;
    credential.salt[0] = 1;
    credential.verifier[0] = 1;
    assert(auth.configure(credential));
    StatusProvider provider({}, nullptr, nullptr);
    alignas(RequestHandler) static unsigned char handler_storage[sizeof(RequestHandler)];
    auto* handler = new (handler_storage) RequestHandler(auth, provider);
    RequestDriver request(driver, *handler, observe_time, nullptr, 1, session_entropy, nullptr, allow_confirmation);
    const bool completed = request.run();
    assert(completed == expect_success);
    assert(request.confirmation_deferred() == expect_pending);
    assert(auth.session_count() == ((expect_success || expect_pending) ? 1u : 0u));
    if (expect_pending) {
        assert(driver.close_transport_eof());
        assert(connection.state() != Connection::State::Closed);
        uint32_t principal = 99;
        assert(auth.validate(true, true, issued_token, ticks(nullptr), principal) == AuthPolicy::Result::Rejected);
        assert(principal == 0);
        handler->clear();
        assert(auth.session_count() == 1);
        auto wrong = issued_token;
        wrong.bytes[0] ^= 1;
        assert(auth.confirm(true, true, wrong, ticks(nullptr)) == AuthPolicy::Result::Rejected);
        assert(auth.confirm(false, true, issued_token, ticks(nullptr)) == AuthPolicy::Result::Unavailable);
        assert(auth.validate(true, true, issued_token, ticks(nullptr), principal) == AuthPolicy::Result::Rejected);
        assert(auth.confirm(true, true, issued_token, ticks(nullptr)) == AuthPolicy::Result::Success);
        assert(auth.validate(true, true, issued_token, ticks(nullptr), principal) == AuthPolicy::Result::Success);
        assert(principal == 7);
        secure_clear(&wrong, sizeof(wrong));
        puts("[PASS] Pending token requires trusted explicit confirmation; TLS closure remains failed");
    }
    assert(handler->wire().size() == 0);
    assert(auth.configured());
    assert(!request.run());
    handler->~RequestHandler();
    printf("[PASS] HTTPS login delivery=%s sessions=%zu\n",
           completed ? "committed" : expect_pending ? "confirmed" : "revoked", auth.session_count());
    secure_clear(&issued_token, sizeof(issued_token));
    wolfSSL_free(ssl);
    wolfSSL_CTX_free(ctx);
    assert(wolfSSL_Cleanup() == WOLFSSL_SUCCESS);
    assert(heap.used() == 0);
    close(fd);
    puts("[PASS] TLS resources reclaimed; heap remaining=0");
    return 0;
}
