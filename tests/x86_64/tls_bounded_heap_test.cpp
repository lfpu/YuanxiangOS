#include "../../apps/web_management/tls/bounded_heap.h"
#include <cassert>
#include <cstdio>
#include <cstring>

using Heap = YuanxiangOS::Web::TLS::BoundedHeap;
static Heap heap;

int main() {
    assert(!heap.allocate(0));
    assert(!heap.allocate(SIZE_MAX));
    auto* a = static_cast<unsigned char*>(heap.allocate(33));
    auto* b = static_cast<unsigned char*>(heap.allocate(64));
    assert(a && b && a != b);
    assert(reinterpret_cast<uintptr_t>(a) % Heap::Alignment == 0);
    assert(heap.used() == 112);
    std::memset(a, 0xa5, 33);
    assert(heap.resize(a, 17) == a);
    assert(heap.resize(a, 33) == a);
    for (unsigned i = 0; i < 17; ++i) assert(a[i] == 0xa5);
    for (unsigned i = 17; i < 33; ++i) assert(a[i] == 0);
    assert(!heap.resize(a, SIZE_MAX));
    assert(a[0] == 0xa5);
    auto* c = static_cast<unsigned char*>(heap.resize(a, 128));
    assert(c && c != a && c[0] == 0xa5);
    assert(!heap.release(a));
    assert(!heap.release(c + 1));
    assert(heap.release(b));
    assert(heap.release(c));
    assert(heap.used() == 0);
    auto* full = static_cast<unsigned char*>(heap.allocate(Heap::Capacity));
    assert(full && !heap.allocate(1));
    for (size_t i = 0; i < Heap::Capacity; ++i) assert(full[i] == 0);
    assert(heap.release(full));
    void* blocks[Heap::MaxBlocks]{};
    for (auto& block : blocks) { block = heap.allocate(1); assert(block); }
    assert(!heap.allocate(1));
    for (auto block : blocks) assert(heap.release(block));
    assert(heap.used() == 0 && heap.peak() == Heap::Capacity);
    for (unsigned round = 0; round < 1000; ++round) {
        void* p = heap.allocate(4096);
        assert(p && heap.release(p));
    }
    assert(heap.used() == 0);
    std::puts("PASS: TLS bounded heap alignment, exhaustion, realloc preservation, secure clearing and 1000 reuse cycles");
}
