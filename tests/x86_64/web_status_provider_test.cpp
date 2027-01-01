#include <assert.h>
#include <stdio.h>
#include <string>
#include "../../apps/web_management/status_provider.h"

using namespace YuanxiangOS::Web;
namespace M = YuanxiangOS::Management;
namespace U = YuanxiangOS::UserABI;
namespace S = U::Service;
namespace Q = U::SystemQuery;
namespace N = U::Network;

namespace {
unsigned calls[5]{};
int fault = 0;
bool permitted = false;
unsigned authorization_calls = 0;

bool authorize(void*, uint32_t principal) {
    ++authorization_calls;
    return permitted && principal == 7;
}
int32_t enumerate(uint32_t index, S::Entry& out) {
    ++calls[0];
    if (fault == 1) return U::PermissionDenied;
    if (index != 0) return 0;
    out = {};
    out.version = S::InterfaceVersion;
    out.id = 1;
    const char name[] = "identity";
    for (size_t i = 0; i < sizeof(name); ++i) out.name[i] = name[i];
    return 1;
}
int32_t inspect(uint32_t id, S::Status& out) {
    ++calls[1];
    if (fault == 2) return U::PermissionDenied;
    out = {S::InterfaceVersion, id, 2, 1, 1, 42, 0, 0};
    if (fault == 6) out.state = 255;
    return 0;
}
int32_t memory(Q::MemoryInfo& out) {
    ++calls[2];
    if (fault == 3) return U::PermissionDenied;
    out = {1024, 512, 128, 384, 4096};
    return 0;
}
int32_t processes(Q::ProcessList& out) {
    ++calls[3];
    if (fault == 4) return U::PermissionDenied;
    out = {};
    out.count = 1;
    out.entries[0] = {42, 1, 100};
    return 0;
}
int32_t network(N::Status& out) {
    ++calls[4];
    out = {0x0a00020fu, 0xffffff00u, 0x0a000202u, 1};
    return fault == 5 ? U::PermissionDenied : 0;
}
const M::SnapshotOperations operations{enumerate, inspect, memory, processes, network};
}

int main() {
    BodyBuffer output;
    StatusProvider provider(operations, authorize, nullptr);
    assert(output.append("stale sensitive data"));
    assert(!provider.collect(0, output));
    assert(output.size() == 0 && authorization_calls == 0);
    assert(!provider.collect(7, output));
    permitted = true;
    assert(!provider.collect(8, output));
    for (auto count : calls) assert(count == 0);
    puts("[PASS] Principal authorization precedes all supervisor queries");

    StatusProvider missing(operations, nullptr, nullptr);
    assert(!missing.collect(7, output));
    for (auto count : calls) assert(count == 0);
    puts("[PASS] Missing authorization callback fails closed");

    assert(provider.collect(7, output));
    const std::string json(output.data(), output.size());
    assert(json.find("\"name\":\"identity\"") != std::string::npos);
    assert(json.find("\"process_count\":1") != std::string::npos);
    assert(json.find("\"link_up\":true") != std::string::npos);
    assert(json.find("\"pid\"") == std::string::npos);
    assert(calls[0] == 2 && calls[1] == 1 && calls[2] == 1 && calls[3] == 1 && calls[4] == 1);
    puts("[PASS] Authorized snapshot uses existing Server Manager contract");

    for (int injected = 1; injected <= 4; ++injected) {
        fault = injected;
        output.clear();
        assert(output.append("stale"));
        assert(!provider.collect(7, output));
        assert(output.size() == 0);
    }
    puts("[PASS] Supervisor transport denial cannot be bypassed by session authorization");

    fault = 5;
    assert(provider.collect(7, output));
    assert(std::string(output.data(), output.size()).find("\"network\":null") != std::string::npos);
    fault = 6;
    assert(!provider.collect(7, output) && output.size() == 0);
    puts("[PASS] Optional network denial and invalid supervisor metadata");

    fault = 0;
    StatusProvider incomplete(M::SnapshotOperations{}, authorize, nullptr);
    assert(!incomplete.collect(7, output) && output.size() == 0);
    assert(provider.collect(7, output));
    permitted = false;
    assert(!provider.collect(7, output) && output.size() == 0);
    puts("[PASS] Missing transport, recovery and authorization revocation");
    printf("Web status provider: PASS 6/6 snapshot_bytes=%zu\n", sizeof(M::ServerSnapshot));
    return 0;
}
