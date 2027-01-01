#include "../../kernel/platform/device_registry.h"
#include <assert.h>

using namespace YuanxiangOS::Platform;

int main() {
    DeviceRegistry registry;
    const PCIDevice gpu{0, 2, 0, 0x1af4, 0x1050, 3, 0};
    const PCIDevice net{0, 3, 0, 0x1af4, 0x1041, 2, 0};
    const PCIDevice block{0, 4, 0, 0x1af4, 0x1042, 1, 0};
    DeviceRecord record{};
    assert(registry.count() == 0);
    assert(!registry.resource_probe_allowed(gpu));
    const auto g = registry.discover(gpu);
    const auto n = registry.discover(net);
    const auto b = registry.discover(block);
    assert(g == 1 && n == 2 && b == 3);
    assert(registry.discover(gpu) == g && registry.count() == 3);
    auto changed = gpu;
    changed.slot = 32;
    assert(!registry.discover(changed));
    assert(registry.inspect(g, record) && record.state == DeviceState::Discovered);
    assert(!registry.begin_probe(g, DriverKind::None));
    assert(!registry.activate(g, DriverKind::VirtioGpu));
    assert(registry.begin_probe(g, DriverKind::VirtioGpu));
    assert(!registry.begin_probe(g, DriverKind::VirtioNet));
    assert(registry.resource_probe_allowed(gpu));
    const PCIMemoryResource high{0xc000000000ULL, 0x4000, true, false};
    assert(registry.add_resource(g, DriverKind::VirtioGpu, 2, high));
    assert(registry.add_resource(g, DriverKind::VirtioGpu, 2, high));
    assert(!registry.add_resource(g, DriverKind::VirtioNet, 0, {0xf0000000ULL, 0x1000, false, false}));
    assert(!registry.add_resource(g, DriverKind::VirtioGpu, 3, {0xf0000000ULL, 0x1000, false, false}));
    assert(!registry.add_resource(g, DriverKind::VirtioGpu, 5, high));
    assert(!registry.add_resource(g, DriverKind::VirtioGpu, 0, {0xf0000001ULL, 0x1000, false, false}));
    assert(!registry.add_resource(g, DriverKind::VirtioGpu, 0, {0xf0000000ULL, 0x3000, false, false}));
    assert(!registry.add_resource(g, DriverKind::VirtioGpu, 0, {0xfffffffffffff000ULL, 0x1000, true, false}));
    assert(registry.activate(g, DriverKind::VirtioGpu));
    assert(!registry.resource_probe_allowed(gpu));
    assert(!registry.add_resource(g, DriverKind::VirtioGpu, 0, {0xf0000000ULL, 0x1000, false, false}));
    assert(registry.begin_probe(n, DriverKind::VirtioNet));
    assert(!registry.add_resource(n, DriverKind::VirtioNet, 0, high));
    const PCIMemoryResource low{0xf0000000ULL, 0x4000, false, false};
    assert(registry.add_resource(n, DriverKind::VirtioNet, 0, low));
    assert(registry.activate(n, DriverKind::VirtioNet));
    assert(!registry.stop(n, DriverKind::VirtioGpu, true));
    assert(registry.stop(n, DriverKind::VirtioNet, false));
    assert(registry.inspect(n, record) && record.state == DeviceState::Quarantined && record.error == DeviceError::ResetUnconfirmed);
    assert(!registry.begin_probe(n, DriverKind::VirtioNet));
    assert(!registry.resource_probe_allowed(net));
    assert(registry.begin_probe(b, DriverKind::VirtioBlk));
    assert(!registry.add_resource(b, DriverKind::VirtioBlk, 0, low));
    assert(registry.stop(g, DriverKind::VirtioGpu, true));
    assert(registry.add_resource(b, DriverKind::VirtioBlk, 0, high));
    assert(registry.fail(b, DriverKind::VirtioBlk, DeviceError::InitializationFailed, true));
    assert(registry.inspect(b, record) && record.state == DeviceState::Failed);
    assert(registry.begin_probe(b, DriverKind::VirtioBlk));
    assert(registry.inspect(b, record) && record.resource_count == 0 && record.error == DeviceError::None);
    assert(registry.activate(b, DriverKind::VirtioBlk));
    assert(registry.fail(b, DriverKind::VirtioBlk, DeviceError::RuntimeFailed, false));
    assert(!registry.begin_probe(b, DriverKind::VirtioBlk));
    assert(registry.pending_events() == 0);
    registry.enable_events();
    // Presence loss must not silently release device resources or IDs.
    assert(registry.observe_presence(n, nullptr));
    assert(registry.inspect(n, record));
    assert(record.presence == DevicePresence::Missing);
    assert(record.state == DeviceState::Quarantined && record.resource_count == 1);
    assert(registry.observe_presence(n, &net));
    assert(!registry.discover(net));
    assert(registry.find(net) == n);
    assert(!registry.begin_probe(n, DriverKind::VirtioNet));
    assert(!registry.observe_presence(g, &net));
    assert(registry.observe_presence(g, nullptr));
    assert(registry.inspect(g, record) && record.state == DeviceState::Stopped);
    assert(record.presence == DevicePresence::Missing);
    assert(!registry.begin_probe(g, DriverKind::VirtioGpu));
    changed = gpu;
    changed.device = 0x1041;
    assert(!registry.discover(changed));
    assert(registry.inspect(g, record));
    assert(record.presence == DevicePresence::IdentityChanged);
    assert(registry.observe_presence(g, &gpu));
    assert(!registry.discover(gpu));
    assert(registry.count() == 3);
    const PCIDevice extra{0, 5, 0, 0x1234, 0x5678, 2, 0};
    const auto e = registry.discover(extra);
    assert(e == 4 && registry.begin_probe(e, DriverKind::Other));
    assert(!registry.add_resource(e, DriverKind::Other, 0, low));
    assert(registry.observe_presence(e, nullptr));
    assert(!registry.resource_probe_allowed(extra));
    assert(!registry.activate(e, DriverKind::Other));
    assert(!registry.add_resource(e, DriverKind::Other, 0, high));
    // Even an optimistic driver confirmation must not release a missing device.
    assert(registry.fail(e, DriverKind::Other, DeviceError::RuntimeFailed, true));
    assert(registry.inspect(e, record) && record.state == DeviceState::Quarantined);
    DeviceEvent event{};
    assert(registry.next_event(event) && event.device_id == n && event.kind == DeviceEventKind::Missing && event.sequence == 1);
    assert(registry.next_event(event) && event.device_id == g && event.kind == DeviceEventKind::Missing && event.sequence == 2);
    assert(registry.next_event(event) && event.device_id == g && event.kind == DeviceEventKind::IdentityChanged && event.sequence == 3);
    assert(registry.next_event(event) && event.device_id == e && event.kind == DeviceEventKind::Discovered && event.sequence == 4);
    assert(registry.next_event(event) && event.device_id == e && event.kind == DeviceEventKind::Missing && event.sequence == 5);
    assert(!registry.next_event(event));
    assert(registry.observe_presence(n, nullptr));
    assert(registry.observe_presence(g, &changed));
    assert(!registry.discover(changed));
    assert(!registry.next_event(event) && registry.event_sequence() == 5);
    assert(registry.discover(extra) == InvalidDeviceId);
    assert(!registry.events_overflowed());
    for (uint32_t i = registry.count(); i < MaxRegisteredDevices; ++i) {
        const PCIDevice device{static_cast<uint8_t>(i + 1), 0, 0, 0x1234, 0x5678, 0xff, 0};
        assert(registry.discover(device) == i + 1);
    }
    assert(!registry.discover({0, 31, 0, 0x1234, 0x5678, 0xff, 0}));
    assert(registry.enumerate(0, record) && record.id == g);
    assert(!registry.enumerate(MaxRegisteredDevices, record));
    assert(registry.pending_events() == MaxRegisteredDevices - 4);
    assert(registry.event_sequence() == 5 + MaxRegisteredDevices - 4);
    // Generate additional presence transitions without recycling any ID.
    for (DeviceId id = 5; id <= MaxRegisteredDevices; ++id)
        assert(registry.observe_presence(id, nullptr));
    assert(registry.events_overflowed());
    assert(registry.count() == MaxRegisteredDevices);
    assert(registry.inspect(MaxRegisteredDevices, record));
    assert(record.presence == DevicePresence::Missing);
    while (registry.next_event(event)) {}
    assert(registry.events_overflowed());
    assert(registry.acknowledge_event_reconciliation(registry.event_sequence()));
    assert(!registry.events_overflowed());
    return 0;
}
