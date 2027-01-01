#include "../../sdk/include/yuanxiangos/server_client.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>

namespace M = YuanxiangOS::Management;
namespace U = YuanxiangOS::UserABI;
namespace S = U::Service;
namespace Q = U::SystemQuery;
namespace N = U::Network;

namespace {
bool inspect_allowed = true;
bool control_allowed = false;
bool enabled = true;
bool network_available = true;
unsigned queries = 0;
unsigned control_attempts = 0;
unsigned mutations = 0;

int32_t enumerate(uint32_t index, S::Entry& out) {
    ++queries;
    if (!inspect_allowed) return U::PermissionDenied;
    if (index) return 0;
    out = {};
    out.version = S::InterfaceVersion;
    out.id = S::SSH;
    std::strcpy(out.name, "ssh");
    return 1;
}
int32_t inspect(uint32_t id, S::Status& out) {
    ++queries;
    if (!inspect_allowed) return U::PermissionDenied;
    if (id != S::SSH) return S::NotFound;
    out = {S::InterfaceVersion, id, enabled ? 2u : 0u, 1u, enabled ? 1u : 0u, enabled ? 42u : 0u, 0, 0};
    return 0;
}
int32_t memory(Q::MemoryInfo& out) {
    ++queries;
    out = {1024, 512, 128, 384, 4096};
    return 0;
}
int32_t processes(Q::ProcessList& out) {
    ++queries;
    out = {};
    out.count = 1;
    out.entries[0] = {42, 2, 100};
    return 0;
}
int32_t network(N::Status& out) {
    ++queries;
    out = {0x0a00020fu, 0xffffff00u, 0x0a000202u, 1};
    return network_available ? 0 : N::NoNetworkAdapter;
}
int32_t control(uint32_t id, bool value) {
    ++control_attempts;
    if (!control_allowed) return U::PermissionDenied;
    assert(id == S::SSH);
    ++mutations;
    enabled = value;
    return 0;
}
void output(void* context, const char* text) {
    static_cast<std::string*>(context)->append(text);
}
const M::ServerClient client({{enumerate, inspect, memory, processes, network}, {enumerate, inspect, control}});
std::string text;
void check(const char* command, bool success, const char* expected) {
    text.clear();
    assert((client.execute(command, output, &text) == 0) == success);
    assert(text.find(expected) != std::string::npos);
}
}

int main() {
    assert(M::ServerClient::recognizes("server status"));
    assert(M::ServerClient::recognizes("  server status"));
    assert(M::ServerClient::recognizes("service list"));
    assert(!M::ServerClient::recognizes("servers"));
    assert(!M::ServerClient::recognizes("serverx status"));
    assert(!M::ServerClient::recognizes(nullptr));
    check("server status", true, "Server status (sequential observations)");
    assert(text.find("Free pages: 512\n") != std::string::npos);
    assert(text.find("42 2 100\n") != std::string::npos);
    assert(text.find("Address: 10.0.2.15\n") != std::string::npos);
    assert(text.find("ssh: Running configured enabled\n") != std::string::npos);
    assert(control_attempts == 0 && mutations == 0);
    network_available = false;
    check("server status", true, "Network status: unavailable");
    assert(text.find("Address:") == std::string::npos);
    network_available = true;
    const unsigned before_invalid = queries;
    for (const auto command : {"server", "server start", "server statusx", "server status extra", "server stop ssh"})
        check(command, false, "Usage:");
    assert(queries == before_invalid && control_attempts == 0);
    inspect_allowed = false;
    check("server status", false, "permission denied");
    assert(text.find("Free pages:") == std::string::npos);
    assert(text.find("Processes:") == std::string::npos);
    check("service stop ssh", false, "permission denied");
    assert(control_attempts == 0);
    inspect_allowed = true;
    check("service list", true, "1 ssh");
    check("service stop ssh", false, "permission denied");
    assert(control_attempts == 1 && mutations == 0 && enabled);
    control_allowed = true;
    check("service stop ssh", true, "Service stop requested.");
    check("server status", true, "ssh: Stopped configured disabled");
    check("service start ssh", true, "Service start requested.");
    assert(control_attempts == 3 && mutations == 2 && enabled);
    std::puts("PASS: unified server client status, formatting, bounded parsing, permission separation and queued service control");
}
