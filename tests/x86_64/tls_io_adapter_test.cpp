#include <assert.h>
#include <stdio.h>
#include "../../apps/web_management/tls/io_adapter.h"

using Adapter = YuanxiangOS::Web::TLS::IoAdapter;
namespace U = YuanxiangOS::UserABI;
namespace N = YuanxiangOS::UserABI::Network;

struct Fixture {
    int32_t result = 0;
    uint32_t requested = 0;
    unsigned reads = 0;
    unsigned writes = 0;
};

static int32_t receive(void* context, char*, uint32_t bytes) {
    auto& f = *static_cast<Fixture*>(context);
    ++f.reads;
    f.requested = bytes;
    return f.result;
}

static int32_t send(void* context, const char*, uint32_t bytes) {
    auto& f = *static_cast<Fixture*>(context);
    ++f.writes;
    f.requested = bytes;
    return f.result;
}

int main() {
    Fixture fixture;
    Adapter adapter({receive, send}, &fixture);
    char buffer[8192]{};

    fixture.result = 100;
    assert(adapter.read(buffer, sizeof(buffer)) == 100);
    assert(fixture.requested == N::MaxTransfer && fixture.reads == 1);
    assert(adapter.write(buffer, sizeof(buffer)) == 100);
    assert(fixture.requested == N::MaxTransfer && fixture.writes == 1);
    puts("[PASS] Bounded partial transfers");

    fixture.result = U::WouldBlock;
    assert(adapter.read(buffer, 32) == WOLFSSL_CBIO_ERR_WANT_READ);
    assert(adapter.write(buffer, 32) == WOLFSSL_CBIO_ERR_WANT_WRITE);
    assert(fixture.reads == 2 && fixture.writes == 2);
    puts("[PASS] Nonblocking retry mapping without internal loops");

    fixture.result = 0;
    assert(adapter.read(buffer, 32) == WOLFSSL_CBIO_ERR_CONN_CLOSE);
    assert(adapter.write(buffer, 32) == WOLFSSL_CBIO_ERR_GENERAL);
    assert(adapter.transport_eof());
    adapter.reset_transport_eof();
    assert(!adapter.transport_eof());
    assert(adapter.read(buffer, 32) == WOLFSSL_CBIO_ERR_CONN_CLOSE);
    assert(adapter.transport_eof());
    puts("[PASS] EOF distinguished from invalid zero-length write result");

    fixture.result = N::ConnectionFailed;
    assert(adapter.read(buffer, 32) == WOLFSSL_CBIO_ERR_CONN_RST);
    assert(!adapter.transport_eof());
    assert(adapter.write(buffer, 32) == WOLFSSL_CBIO_ERR_CONN_RST);
    fixture.result = N::TimedOut;
    assert(adapter.read(buffer, 32) == WOLFSSL_CBIO_ERR_TIMEOUT);
    assert(!adapter.transport_eof());
    assert(adapter.write(buffer, 32) == WOLFSSL_CBIO_ERR_TIMEOUT);
    fixture.result = U::PermissionDenied;
    assert(adapter.read(buffer, 32) == WOLFSSL_CBIO_ERR_GENERAL);
    assert(adapter.write(buffer, 32) == WOLFSSL_CBIO_ERR_GENERAL);
    puts("[PASS] Terminal failures and timeout propagation");

    fixture.result = 33;
    assert(adapter.read(buffer, 32) == WOLFSSL_CBIO_ERR_GENERAL);
    assert(adapter.write(buffer, 32) == WOLFSSL_CBIO_ERR_GENERAL);
    puts("[PASS] Impossible transport byte counts rejected");

    const unsigned read_count = fixture.reads;
    const unsigned write_count = fixture.writes;
    assert(adapter.read(nullptr, 32) == WOLFSSL_CBIO_ERR_GENERAL);
    assert(adapter.write(nullptr, 32) == WOLFSSL_CBIO_ERR_GENERAL);
    assert(adapter.read(buffer, 0) == WOLFSSL_CBIO_ERR_GENERAL);
    assert(adapter.write(buffer, -1) == WOLFSSL_CBIO_ERR_GENERAL);
    Adapter missing({}, nullptr);
    assert(missing.read(buffer, 32) == WOLFSSL_CBIO_ERR_GENERAL);
    assert(missing.write(buffer, 32) == WOLFSSL_CBIO_ERR_GENERAL);
    assert(fixture.reads == read_count && fixture.writes == write_count);
    puts("[PASS] Invalid arguments rejected before transport access");
    puts("TLS IO adapter: PASS 6/6");
    return 0;
}
