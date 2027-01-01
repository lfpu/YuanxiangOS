#include "../../kernel/services/service_registry.h"
#include <cassert>
#include <cstdio>

using namespace YuanxiangOS::Services;

namespace {
ServiceRegistry registry;
unsigned poll_order = 0;
bool enabled = false;
unsigned requests = 0;

void poll_first() {
    assert(poll_order == 0);
    poll_order = 1;
    assert(!registry.poll());
    assert(!registry.request_enabled(1, false));
    ServiceStatus status{};
    assert(!registry.inspect(1, status));
}

void poll_second() {
    assert(poll_order == 1);
    poll_order = 2;
}

void noop_poll() {}

void dependency_first() {
    assert(poll_order == 0);
    poll_order = 1;
}

void dependency_second() {
    assert(poll_order == 1);
    poll_order = 2;
}

void dependency_third() {
    assert(poll_order == 2);
    poll_order = 3;
}

bool request(bool value) {
    ++requests;
    enabled = value;
    return true;
}

bool rejected_request(bool) { return false; }

ServiceStatus status() {
    return {enabled ? ServiceState::Running : ServiceState::Stopped,
            true, enabled, enabled ? 7u : 0u, 0};
}

constexpr ServiceOperations operations = {noop_poll, request, status};
}

int main() {
    ServiceStatus output{};
    ServiceId id = 99;
    const char* name = nullptr;
    assert(!registry.ready());
    assert(!registry.poll());
    assert(!registry.inspect(1, output));
    assert(!registry.request_enabled(1, true));
    assert(!registry.enumerate(0, id, name));
    assert(id == InvalidServiceId);
    assert(!registry.add({0, "invalid", operations}));
    assert(!registry.add({1, nullptr, operations}));
    assert(!registry.add({1, "", operations}));
    assert(!registry.add({1, "SSH", operations}));
    assert(!registry.add({1, "bad name", operations}));
    assert(!registry.add({1, "123456789012345678901234", operations}));
    assert(!registry.add({1, "ssh", {nullptr, request, status}}));
    assert(!registry.add({1, "ssh", {noop_poll, nullptr, status}}));
    assert(!registry.add({1, "ssh", {noop_poll, request, nullptr}}));
    assert(registry.add({1, "ssh", {poll_first, request, status}}));
    assert(!registry.add({1, "other", operations}));
    assert(!registry.add({2, "ssh", operations}));
    assert(registry.add({2, "network", {poll_second, rejected_request, status}}));
    assert(registry.count() == 2);
    assert(registry.seal());
    assert(registry.ready());
    assert(!registry.seal());
    assert(!registry.add({3, "logging", operations}));
    assert(registry.enumerate(0, id, name));
    assert(id == 1 && name[0] == 's');
    assert(registry.enumerate(1, id, name));
    assert(id == 2 && name[0] == 'n');
    assert(!registry.enumerate(2, id, name));
    assert(id == InvalidServiceId && name == nullptr);
    assert(!registry.inspect(999, output));
    assert(!registry.request_enabled(999, true));
    assert(!registry.request_enabled(2, true));
    assert(registry.request_enabled(1, true));
    assert(registry.inspect(1, output));
    assert(output.state == ServiceState::Running && output.pid == 7);
    assert(output.enabled && output.configured);
    assert(registry.poll());
    assert(poll_order == 2 && requests == 1);
    assert(registry.request_enabled(1, false));
    assert(registry.inspect(1, output));
    assert(output.state == ServiceState::Stopped && !output.enabled && output.pid == 0);
    assert(requests == 2);

    ServiceRegistry full;
    const char* names[] = {"one", "two", "three", "four", "five", "six", "seven", "eight"};
    static_assert(MaxServices == 8, "Update capacity fixture");
    for (uint32_t i = 0; i < MaxServices; ++i) {
        assert(full.add({i + 1, names[i], operations}));
    }
    assert(full.count() == MaxServices);
    assert(!full.add({9, "overflow", operations}));
    assert(full.seal());
    assert(full.poll());

    ServiceRegistry empty;
    assert(empty.seal());
    assert(empty.poll());
    assert(empty.count() == 0);
    assert(!empty.inspect(1, output));
    ServiceRegistry graph;
    assert(graph.add({1, "ssh", {dependency_third, request, status}, {2, 3}}));
    assert(graph.add({2, "network", {dependency_second, request, status}, {3}}));
    assert(graph.add({3, "platform", {dependency_first, request, status}}));
    assert(graph.seal());
    assert(graph.enumerate(0, id, name) && id == 1);
    assert(graph.enumerate(1, id, name) && id == 2);
    for (unsigned round = 0; round < 3; ++round) {
        poll_order = 0;
        assert(graph.poll());
        assert(poll_order == 3);
    }

    ServiceRegistry missing;
    assert(missing.add({1, "ssh", operations, {2}}));
    assert(!missing.seal());
    assert(!missing.ready() && !missing.poll());
    assert(!missing.inspect(1, output));
    assert(missing.add({2, "network", operations}));
    assert(missing.seal());
    assert(missing.poll());

    ServiceRegistry self;
    assert(self.add({1, "self", operations, {1}}));
    assert(!self.seal() && !self.poll());

    ServiceRegistry cycle;
    assert(cycle.add({1, "one", operations, {2}}));
    assert(cycle.add({2, "two", operations, {3}}));
    assert(cycle.add({3, "three", operations, {1}}));
    assert(cycle.add({4, "independent", operations}));
    assert(!cycle.seal() && !cycle.ready());
    assert(!cycle.poll());
    assert(!cycle.request_enabled(4, true));

    ServiceRegistry duplicate;
    assert(duplicate.add({1, "ssh", operations, {2, 2}}));
    assert(duplicate.add({2, "network", operations}));
    assert(!duplicate.seal());
    std::puts("PASS: service registry dependency DAG, missing/self/duplicate/cyclic dependency rejection, stable enumeration, reentrancy and capacity");
    return 0;
}
