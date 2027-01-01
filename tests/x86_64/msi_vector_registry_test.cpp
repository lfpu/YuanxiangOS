#include "../../kernel/platform/msi_vector_registry.h"
#include <assert.h>

using namespace YuanxiangOS::Platform::Msi;

struct Context {
    VectorRegistry* registry;
    uint8_t vector;
    unsigned calls;
};

bool handler(void* argument) {
    auto& context = *static_cast<Context*>(argument);
    ++context.calls;
    assert(!context.registry->dispatch(context.vector));
    assert(!context.registry->retire(context.vector, 1, true));
    assert(context.registry->reserve(99) == InvalidVector);
    return true;
}

bool unclaimed(void*) { return false; }

int main() {
    VectorRegistry registry;
    VectorRecord record{};
    assert(registry.reserve(0) == InvalidVector);
    assert(!registry.inspect(0x40, record));
    assert(!registry.inspect(0x80, record));
    const auto first = registry.reserve(1);
    assert(first == FirstVector);
    assert(registry.reserve(1) == InvalidVector);
    assert(registry.inspect(first, record));
    assert(record.state == VectorState::Reserved && record.owner == 1);
    assert(!registry.dispatch(first));
    Context context{&registry, first, 0};
    assert(!registry.activate(first, 2, handler, &context));
    assert(!registry.activate(first, 1, nullptr, &context));
    assert(registry.activate(first, 1, handler, &context));
    assert(!registry.activate(first, 1, handler, &context));
    assert(registry.dispatch(first));
    assert(context.calls == 1);
    assert(registry.inspect(first, record));
    assert(record.stats.dispatched == 1 && record.stats.handled == 1);
    assert(!registry.retire(first, 2, true));
    assert(registry.retire(first, 1, true));
    assert(!registry.dispatch(first));
    assert(!registry.activate(first, 1, handler, &context));
    assert(registry.inspect(first, record));
    assert(record.state == VectorState::Retired && !record.handler);
    const auto second = registry.reserve(1);
    assert(second == FirstVector + 1);
    assert(registry.activate(second, 1, unclaimed, nullptr));
    assert(!registry.dispatch(second));
    assert(registry.inspect(second, record));
    assert(record.stats.dispatched == 1 && record.stats.unclaimed == 1);
    assert(registry.retire(second, 1, false));
    assert(registry.inspect(second, record));
    assert(record.state == VectorState::Quarantined && !record.handler);
    assert(!registry.dispatch(second));
    assert(!registry.retire(second, 1, true));
    assert(registry.reserve(1) == InvalidVector);
    for (uint32_t i = 2; i < VectorCount; ++i)
        assert(registry.reserve(i) == FirstVector + i);
    assert(registry.reserve(100) == InvalidVector);
    assert(registry.retire(LastVector, VectorCount - 1, true));
    assert(registry.reserve(100) == InvalidVector);
    assert(context.calls == 1);
    return 0;
}
