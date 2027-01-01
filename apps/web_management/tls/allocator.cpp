#include "bounded_heap.h"
#include <yuanxiangos/syscall.h>

namespace {
YuanxiangOS::Web::TLS::BoundedHeap heap;
}

extern "C" void* malloc(size_t bytes) noexcept {
    return heap.allocate(bytes);
}

extern "C" void free(void* pointer) noexcept {
    if (!heap.release(pointer)) YuanxiangOS::UserABI::exit(130);
}

extern "C" void* realloc(void* pointer, size_t bytes) noexcept {
    return heap.resize(pointer, bytes);
}

extern "C" size_t yuanxiangos_tls_heap_used() noexcept {
    return heap.used();
}

extern "C" size_t yuanxiangos_tls_heap_peak() noexcept {
    return heap.peak();
}
