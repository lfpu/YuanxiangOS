#include "../../sdk/include/yuanxiangos/server_snapshot.h"
#include <cassert>
#include <cstdio>
#include <cstring>

namespace M = YuanxiangOS::Management;
namespace U = YuanxiangOS::UserABI;
namespace S = U::Service;
namespace Q = U::SystemQuery;
namespace N = U::Network;

namespace {
enum class Fault { None, EnumerateDenied, InspectDenied, InvalidVersion, DuplicateId, DuplicateName, InvalidName, UnterminatedName, InvalidState, InvalidStatusId, InvalidFlags, Overflow, MemoryDenied, InvalidMemory, ProcessDenied, ProcessOverflow, DuplicatePid, ZeroPid, EmptyProcessState, InvalidProcessState, NetworkUnavailable, NetworkDenied, InvalidNetwork, UnexpectedResult };
Fault fault = Fault::None;
unsigned enumerate_calls = 0;
unsigned inspect_calls = 0;
unsigned memory_calls = 0;
unsigned process_calls = 0;
unsigned network_calls = 0;
constexpr const char* names[] = {"ssh", "network", "logging", "identity", "watchdog", "extra-a", "extra-b", "extra-c", "extra-d"};

int32_t enumerate(uint32_t index, S::Entry& out) {
    ++enumerate_calls;
    if (fault == Fault::EnumerateDenied) return U::PermissionDenied;
    if (index >= (fault == Fault::Overflow ? 9u : 5u)) return 0;
    out = {};
    out.version = fault == Fault::InvalidVersion ? 0 : S::InterfaceVersion;
    out.id = fault == Fault::DuplicateId && index == 1 ? 1 : index + 1;
    std::strcpy(out.name, fault == Fault::DuplicateName && index == 1 ? names[0] : names[index]);
    if (fault == Fault::InvalidName) out.name[0] = '/';
    if (fault == Fault::UnterminatedName) std::memset(out.name, 'a', sizeof(out.name));
    return fault == Fault::UnexpectedResult ? 2 : 1;
}

int32_t inspect(uint32_t id, S::Status& out) {
    ++inspect_calls;
    if (fault == Fault::InspectDenied) return U::PermissionDenied;
    out = {S::InterfaceVersion, id, 2, 1, 1, id == 1 ? 42u : 0u, 0, 0};
    if (fault == Fault::InvalidState) out.state = 99;
    if (fault == Fault::InvalidStatusId) out.id = id + 1;
    if (fault == Fault::InvalidFlags) out.enabled = 2;
    return 0;
}

int32_t memory(Q::MemoryInfo& out) {
    ++memory_calls;
    if (fault == Fault::MemoryDenied) return U::PermissionDenied;
    out = {1024, 512, 128, 384, 4096};
    if (fault == Fault::InvalidMemory) out.allocated_pages = 1024;
    return 0;
}

int32_t processes(Q::ProcessList& out) {
    ++process_calls;
    if (fault == Fault::ProcessDenied) return U::PermissionDenied;
    out = {};
    out.count = 2;
    out.entries[0] = {42, 1, 100};
    out.entries[1] = {43, 2, 10};
    if (fault == Fault::ProcessOverflow) out.count = Q::ProcessCapacity + 1;
    if (fault == Fault::DuplicatePid) out.entries[1].pid = 42;
    if (fault == Fault::ZeroPid) out.entries[0].pid = 0;
    if (fault == Fault::EmptyProcessState) out.entries[0].state = 0;
    if (fault == Fault::InvalidProcessState) out.entries[0].state = 6;
    return 0;
}

int32_t network(N::Status& out) {
    ++network_calls;
    out = {0x0a00020fu, 0xffffff00u, 0x0a000202u, 1};
    if (fault == Fault::NetworkUnavailable) return N::NoNetworkAdapter;
    if (fault == Fault::NetworkDenied) return U::PermissionDenied;
    if (fault == Fault::InvalidNetwork) out.link_up = 2;
    return 0;
}

const M::SnapshotOperations ops{enumerate, inspect, memory, processes, network};

void reject(Fault injected, int32_t expected) {
    fault = injected;
    M::ServerSnapshot out{};
    out.service_count = 5;
    out.memory.total_pages = 100;
    out.processes.count = 1;
    out.network.link_up = 1;
    assert(M::collect_snapshot(ops, out) == expected);
    assert(out.service_count == 0 && out.memory.total_pages == 0);
    assert(out.processes.count == 0 && out.network.link_up == 0);
    assert(out.services[0].entry.id == 0);
}
}

int main() {
    M::ServerSnapshot out{};
    assert(M::collect_snapshot(ops, out) == 0);
    assert(out.service_count == 5);
    assert(enumerate_calls == 6 && inspect_calls == 5);
    assert(memory_calls == 1 && process_calls == 1 && network_calls == 1);
    for (unsigned i = 0; i < 5; ++i) {
        assert(out.services[i].entry.id == i + 1);
        assert(out.services[i].status.id == i + 1);
        assert(std::strcmp(out.services[i].entry.name, names[i]) == 0);
    }
    assert(out.memory.free_pages == 512 && out.processes.count == 2);
    assert(out.network_result == 0 && out.network.link_up == 1);
    reject(Fault::EnumerateDenied, U::PermissionDenied);
    reject(Fault::InspectDenied, U::PermissionDenied);
    reject(Fault::MemoryDenied, U::PermissionDenied);
    reject(Fault::ProcessDenied, U::PermissionDenied);
    const Fault malformed[] = {Fault::InvalidVersion, Fault::DuplicateId, Fault::DuplicateName, Fault::InvalidName, Fault::UnterminatedName, Fault::InvalidState, Fault::InvalidStatusId, Fault::InvalidFlags, Fault::Overflow, Fault::InvalidMemory, Fault::ProcessOverflow, Fault::DuplicatePid, Fault::ZeroPid, Fault::EmptyProcessState, Fault::InvalidProcessState, Fault::InvalidNetwork, Fault::UnexpectedResult};
    for (auto injected : malformed) reject(injected, U::InvalidArgument);
    fault = Fault::NetworkUnavailable;
    assert(M::collect_snapshot(ops, out) == 0);
    assert(out.service_count == 5 && out.network_result == N::NoNetworkAdapter);
    assert(out.network.address == 0 && out.network.link_up == 0);
    fault = Fault::NetworkDenied;
    assert(M::collect_snapshot(ops, out) == 0);
    assert(out.network_result == U::PermissionDenied && out.network.address == 0);
    auto missing = ops;
    missing.inspect = nullptr;
    assert(M::collect_snapshot(missing, out) == U::NotImplemented);
    assert(out.service_count == 0);
    std::puts("PASS: server snapshot inventory, bounded enumeration, malformed response rejection, authorization propagation, cleared failure output and optional network status");
}
