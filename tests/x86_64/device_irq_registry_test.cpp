#include "../../kernel/platform/device_irq_registry.h"
#include <assert.h>
#include <initializer_list>

using namespace YuanxiangOS::Platform;

struct FakeDevice {
    unsigned calls = 0;
    bool pending = false;
};

static bool handle(void* context) {
    auto& device = *static_cast<FakeDevice*>(context);
    ++device.calls;
    const bool result = device.pending;
    device.pending = false;
    return result;
}

struct ReentrantDevice {
    DeviceIrqRegistry* registry;
    unsigned calls;
};

static bool reentrant(void* context) {
    auto& device = *static_cast<ReentrantDevice*>(context);
    ++device.calls;
    assert(!device.registry->unsubscribe(10, 99));
    assert(!device.registry->subscribe(11, 100, handle, nullptr));
    assert(!device.registry->dispatch(10));
    return true;
}

static void test_storm_guard() {
    DeviceIrqGuard unclaimed;
    for (unsigned i = 0; i < DeviceIrqUnclaimedLimit - 1u; ++i)
        assert(unclaimed.observe(false) == DeviceIrqFault::None);
    assert(unclaimed.observe(true) == DeviceIrqFault::None);
    for (unsigned i = 0; i < DeviceIrqUnclaimedLimit - 1u; ++i) {
        unclaimed.service_checkpoint();
        assert(unclaimed.observe(false) == DeviceIrqFault::None);
    }
    assert(unclaimed.observe(false) == DeviceIrqFault::UnclaimedStorm);
    unclaimed.service_checkpoint();
    assert(unclaimed.observe(true) == DeviceIrqFault::UnclaimedStorm);

    DeviceIrqGuard claimed;
    for (unsigned cycle = 0; cycle < 4; ++cycle) {
        for (unsigned i = 0; i < DeviceIrqBurstLimit - 1u; ++i)
            assert(claimed.observe(true) == DeviceIrqFault::None);
        claimed.service_checkpoint();
    }
    for (unsigned i = 0; i < DeviceIrqBurstLimit - 1u; ++i)
        assert(claimed.observe(true) == DeviceIrqFault::None);
    assert(claimed.observe(true) == DeviceIrqFault::DispatchBudgetExceeded);
    claimed.service_checkpoint();
    assert(claimed.observe(false) == DeviceIrqFault::DispatchBudgetExceeded);

    DeviceIrqGuard independent;
    assert(independent.observe(true) == DeviceIrqFault::None);
}

int main() {
    test_storm_guard();
    DeviceIrqRegistry registry;
    FakeDevice a{}, b{};
    for (uint8_t line : {0, 1, 2, 8, 12, 13, 14, 15, 16, 255}) {
        assert(!registry.subscribe(line, 1, handle, &a));
        assert(!registry.unsubscribe(line, 1));
        assert(!registry.dispatch(line));
        assert(registry.count(line) == 0);
    }
    assert(!registry.subscribe(11, 0, handle, &a));
    assert(!registry.subscribe(11, 1, nullptr, &a));
    assert(registry.subscribe(11, 1, handle, &a));
    assert(registry.subscribe(11, 2, handle, &b));
    assert(!registry.subscribe(11, 1, handle, &a));
    assert(!registry.subscribe(10, 1, handle, &a));
    assert(registry.count(11) == 2);
    a.pending = b.pending = true;
    assert(registry.dispatch(11));
    assert(a.calls == 1 && b.calls == 1 && !a.pending && !b.pending);
    assert(!registry.dispatch(11));
    b.pending = true;
    assert(registry.dispatch(11));
    const auto stats = registry.stats(11);
    assert(stats.dispatched == 3 && stats.handled == 2 && stats.unclaimed == 1);
    assert(a.calls == 3 && b.calls == 3);
    assert(registry.unsubscribe(11, 1));
    assert(!registry.unsubscribe(11, 1));
    b.pending = true;
    assert(registry.dispatch(11));
    assert(a.calls == 3 && b.calls == 4);
    assert(registry.unsubscribe(11, 2));
    assert(registry.count(11) == 0);
    FakeDevice devices[MaxDeviceIrqSubscribers]{};
    for (unsigned i = 0; i < MaxDeviceIrqSubscribers; ++i)
        assert(registry.subscribe(5, i + 10, handle, &devices[i]));
    assert(!registry.subscribe(5, 50, handle, &a));
    assert(registry.count(5) == MaxDeviceIrqSubscribers);
    assert(registry.unsubscribe(5, 10));
    assert(registry.subscribe(5, 50, handle, &a));
    ReentrantDevice r{&registry, 0};
    assert(registry.subscribe(10, 99, reentrant, &r));
    assert(registry.dispatch(10));
    assert(r.calls == 1 && registry.count(10) == 1 && registry.count(11) == 0);
    assert(registry.unsubscribe(10, 99));
    return 0;
}
