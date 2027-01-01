#include "../../kernel/platform/device_event_queue.h"
#include <assert.h>

using namespace YuanxiangOS::Platform;

int main() {
    DeviceEventQueue queue;
    DeviceEvent event{};
    assert(!queue.pop(event));
    assert(!queue.push(0, DeviceEventKind::Discovered));
    assert(!queue.push(1, static_cast<DeviceEventKind>(255)));
    assert(queue.sequence() == 0);
    assert(queue.push(1, DeviceEventKind::Discovered));
    assert(queue.push(1, DeviceEventKind::Missing));
    assert(queue.push(1, DeviceEventKind::IdentityChanged));
    assert(queue.pop(event) && event.device_id == 1 && event.sequence == 1 && event.kind == DeviceEventKind::Discovered);
    assert(queue.pop(event) && event.sequence == 2 && event.kind == DeviceEventKind::Missing);
    assert(queue.pop(event) && event.sequence == 3 && event.kind == DeviceEventKind::IdentityChanged);
    for (uint32_t i = 0; i < DeviceEventQueue::Capacity; ++i)
        assert(queue.push(i + 1, DeviceEventKind::Discovered));
    assert(queue.count() == DeviceEventQueue::Capacity);
    assert(!queue.push(1, DeviceEventKind::Missing));
    assert(queue.overflowed());
    assert(!queue.acknowledge_reconciliation(queue.sequence()));
    for (uint32_t i = 0; i < DeviceEventQueue::Capacity; ++i) {
        assert(queue.pop(event));
        assert(event.device_id == i + 1 && event.sequence == i + 4);
    }
    assert(queue.overflowed() && queue.count() == 0);
    const auto stale = queue.sequence();
    assert(queue.push(99, DeviceEventKind::IdentityChanged));
    assert(queue.pop(event) && event.device_id == 99 && event.sequence == stale + 1);
    assert(!queue.acknowledge_reconciliation(stale));
    assert(queue.acknowledge_reconciliation(queue.sequence()));
    assert(!queue.overflowed());
    for (uint32_t i = 0; i < 1024; ++i) {
        assert(queue.push(i + 1, DeviceEventKind::Missing));
        assert(queue.pop(event) && event.device_id == i + 1);
    }
    assert(!queue.pop(event));
    return 0;
}
