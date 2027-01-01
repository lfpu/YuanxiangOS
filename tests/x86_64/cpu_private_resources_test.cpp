#include "../../kernel/platform/cpu_private_resources.h"
#include <cassert>
#include <cstdio>

using namespace YuanxiangOS::Platform::CpuRuntime;

namespace {
uintptr_t next_address = 0x200000;
uint32_t allocations = 0;
uint32_t releases = 0;
uint32_t clears = 0;
bool fail_allocate = false;
bool fail_validate = false;
bool fail_clear = false;
bool fail_release = false;

uintptr_t allocate(uint32_t pages) {
    assert(pages == PrivateStackPages);
    if (fail_allocate) return 0;
    ++allocations;
    return next_address;
}
bool validate(uintptr_t address, uint32_t pages) {
    assert(address == next_address && pages == PrivateStackPages);
    return !fail_validate;
}
bool clear(uintptr_t address, uint32_t pages) {
    assert(address == next_address && pages == PrivateStackPages);
    ++clears;
    return !fail_clear;
}
bool release(uintptr_t address, uint32_t pages) {
    assert(address == next_address && pages == PrivateStackPages);
    if (fail_release) return false;
    ++releases;
    return true;
}
const StackOperations operations{allocate, validate, clear, release};
const CpuEntry ap{1, 42, State::Discovered};
}

int main() {
    {
        PrivateResources resource;
        assert(!resource.prepare({0, 0, State::BootstrapOnline}, operations));
        assert(!resource.prepare({MaxRuntimeCpus, 42, State::Discovered}, operations));
        assert(allocations == 0);
        assert(!resource.publish());
        assert(!resource.prepare_descriptors());
        assert(resource.prepare(ap, operations));
        assert(resource.state() == ResourceState::Prepared);
        assert(resource.logical_id() == 1 && resource.apic_id() == 42);
        assert(resource.kernel_stack_top() == next_address + 32768);
        assert(resource.ist_stack_top() == next_address + 49152);
        assert(!resource.publish());
        assert(resource.prepare_descriptors());
        assert(resource.descriptors().tss().rsp0 == resource.kernel_stack_top());
        assert(resource.descriptors().tss().ist[0] == resource.ist_stack_top());
        assert(!resource.prepare_descriptors());
        assert(resource.release_unstarted(operations));
        assert(resource.base() == 0 && resource.state() == ResourceState::Empty);
        assert(!resource.reusable());
        assert(!resource.prepare(ap, operations));
        assert(resource.release_unstarted(operations));
        assert(allocations == 1 && releases == 1 && clears == 2);
    }
    std::puts("[PASS] AP-only ownership, private stack layout, descriptors and exact unstarted reclamation");
    {
        PrivateResources resource;
        fail_allocate = true;
        assert(!resource.prepare(ap, operations));
        fail_allocate = false;
        assert(resource.reusable());
        fail_validate = true;
        const auto previous_clears = clears;
        assert(!resource.prepare(ap, operations));
        assert(clears == previous_clears);
        fail_validate = false;
        fail_clear = true;
        assert(!resource.prepare(ap, operations));
        fail_clear = false;
        assert(resource.reusable());
        assert(allocations == releases);
        assert(resource.prepare(ap, operations));
        assert(resource.release_unstarted(operations));
        assert(resource.reusable());
    }
    std::puts("[PASS] Allocation, mapping and initialization failure rollback");
    {
        PrivateResources resource;
        next_address = 0xfffff000ULL;
        assert(!resource.prepare(ap, operations));
        next_address = 0x8000;
        assert(!resource.prepare(ap, operations));
        next_address = 0x200001;
        assert(!resource.prepare(ap, operations));
        next_address = 0x200000;
        assert(resource.reusable());
        assert(allocations == releases);
    }
    std::puts("[PASS] Low-memory, alignment and physical-limit rejection");
    {
        PrivateResources resource;
        assert(resource.prepare(ap, operations));
        assert(resource.prepare_descriptors());
        assert(resource.publish());
        const auto previous_releases = releases;
        assert(!resource.release_unstarted(operations));
        assert(!resource.publish());
        resource.quarantine();
        assert(resource.state() == ResourceState::Quarantined);
        assert(!resource.release_unstarted(operations));
        assert(resource.base() == next_address && releases == previous_releases);
    }
    std::puts("[PASS] Published AP resources retained after unconfirmed startup");
    {
        PrivateResources resource;
        fail_validate = true;
        fail_release = true;
        assert(!resource.prepare(ap, operations));
        assert(resource.state() == ResourceState::Quarantined);
        assert(resource.base() == next_address);
        assert(!resource.reusable());
        fail_validate = false;
        fail_release = false;
        assert(!resource.release_unstarted(operations));
    }
    std::puts("[PASS] Failed rollback retains allocation ownership");
    return 0;
}
