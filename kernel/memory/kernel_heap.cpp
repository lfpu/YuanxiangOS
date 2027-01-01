#include "kernel_heap.h"
#include "physical_memory.h"
#include "../sync/irq_spinlock.h"

namespace YuanxiangOS {
namespace Memory {
namespace {

constexpr uint32_t BlockMagic = 0x48454150u;
constexpr size_t Align = KernelHeap::Alignment;

struct alignas(16) Block {
    uint32_t magic;
    bool used;
    size_t size;
    Block* next;
    Block* prev;
};

static_assert(sizeof(Block) % Align == 0, "Heap header alignment");

Block* head = nullptr;
uintptr_t heap_base = 0;
size_t heap_capacity = 0;
Sync::SpinLock heap_lock;
Sync::AtomicU32 initialized;

void initialize_block(Block* b, size_t size, Block* prev, Block* next) {
    b->magic = BlockMagic;
    b->used = false;
    b->size = size;
    b->prev = prev;
    b->next = next;
}

void* payload(Block* b) {
    return reinterpret_cast<uint8_t*>(b) + sizeof(Block);
}

void merge_next(Block* b) {
    Block* next = b->next;
    if (!next || b->used || next->used) return;
    if (reinterpret_cast<uint8_t*>(payload(b)) + b->size != reinterpret_cast<uint8_t*>(next)) return;
    b->size += sizeof(Block) + next->size;
    b->next = next->next;
    if (b->next) b->next->prev = b;
    next->magic = 0;
}

} // namespace

// Boot-only initialization. Never acquire the lower-ranked PMM lock
// while holding the Heap lock. Publish only fully initialized metadata.
bool KernelHeap::init(uint32_t pages) {
    if (initialized.load_acquire()) return true;
    if (!PhysicalMemory::ready() || !pages || pages > 0xFFFFFFFFu / PageSize) return false;
    const size_t bytes = static_cast<size_t>(pages) * PageSize;
    if (bytes < sizeof(Block) + Align) return false;
    const uintptr_t address = PhysicalMemory::allocate(pages);
    if (!address) return false;
    // Keep the complete heap range representable by uintptr_t.
    if (bytes > static_cast<uintptr_t>(-1) - address) {
        PhysicalMemory::release(address, pages);
        return false;
    }
    heap_base = address;
    heap_capacity = bytes;
    head = reinterpret_cast<Block*>(address);
    initialize_block(head, bytes - sizeof(Block), nullptr, nullptr);
    initialized.store_release(1);
    return true;
}

bool KernelHeap::ready() { return initialized.load_acquire() != 0; }

void* KernelHeap::allocate(size_t bytes) {
    if (!ready()) return nullptr;
    Sync::IrqSpinGuard guard(heap_lock);
    if (!head || !bytes || bytes > static_cast<size_t>(-1) - (Align - 1)) return nullptr;
    bytes = (bytes + Align - 1) & ~(Align - 1);
    for (Block* b = head; b; b = b->next) {
        if (b->magic != BlockMagic) return nullptr;
        if (b->used || b->size < bytes) continue;
        if (b->size - bytes >= sizeof(Block) + Align) {
            Block* split = reinterpret_cast<Block*>(reinterpret_cast<uint8_t*>(payload(b)) + bytes);
            initialize_block(split, b->size - bytes - sizeof(Block), b, b->next);
            if (split->next) split->next->prev = split;
            b->next = split;
            b->size = bytes;
        }
        b->used = true;
        return payload(b);
    }
    return nullptr;
}

bool KernelHeap::release(void* pointer) {
    if (!ready()) return false;
    Sync::IrqSpinGuard guard(heap_lock);
    if (!head || !pointer) return false;
    const uintptr_t address = reinterpret_cast<uintptr_t>(pointer);
    if ((address & (Align - 1)) || address < heap_base + sizeof(Block) ||
        address >= heap_base + heap_capacity) return false;
    // Match an actual block payload rather than trusting memory preceding
    // an arbitrary caller-provided pointer.
    for (Block* b = head; b; b = b->next) {
        if (b->magic != BlockMagic) return false;
        if (payload(b) != pointer) continue;
        if (!b->used) return false;
        b->used = false;
        merge_next(b);
        if (b->prev && !b->prev->used) merge_next(b->prev);
        return true;
    }
    return false;
}

HeapStats KernelHeap::stats() {
    HeapStats result = {};
    if (!ready()) return result;
    Sync::IrqSpinGuard guard(heap_lock);
    if (!head) return result;
    result.capacity = heap_capacity;
    for (Block* b = head; b; b = b->next) {
        if (b->magic != BlockMagic) break;
        if (b->used) {
            result.allocated_bytes += b->size;
            ++result.allocated_blocks;
        } else {
            result.free_bytes += b->size;
            ++result.free_blocks;
        }
    }
    return result;
}

// Composite boot test requires allocation callers to be quiescent.
// Its public allocator calls acquire the lock independently.
bool KernelHeap::self_test() {
    if (!ready()) return false;
    const HeapStats before = stats();
    if (before.free_bytes < 4096) return false;
    bool ok = true;
    void* a = allocate(17);
    void* b = allocate(256);
    void* c = allocate(1024);
    if (!a || !b || !c) ok = false;
    if (a && b && c) {
        const uintptr_t aa = reinterpret_cast<uintptr_t>(a);
        const uintptr_t bb = reinterpret_cast<uintptr_t>(b);
        const uintptr_t cc = reinterpret_cast<uintptr_t>(c);
        if ((aa | bb | cc) & (Align - 1)) ok = false;
        if (aa + 32 > bb || bb + 256 > cc) ok = false;
        volatile uint8_t* pa = static_cast<volatile uint8_t*>(a);
        volatile uint8_t* pb = static_cast<volatile uint8_t*>(b);
        volatile uint8_t* pc = static_cast<volatile uint8_t*>(c);
        for (size_t i = 0; i < 17; ++i) pa[i] = 0xA5;
        for (size_t i = 0; i < 256; ++i) pb[i] = 0x5A;
        for (size_t i = 0; i < 1024; ++i) pc[i] = 0x3C;
        for (size_t i = 0; i < 17; ++i) if (pa[i] != 0xA5) ok = false;
        for (size_t i = 0; i < 256; ++i) if (pb[i] != 0x5A) ok = false;
        for (size_t i = 0; i < 1024; ++i) if (pc[i] != 0x3C) ok = false;
        if (release(reinterpret_cast<void*>(bb + 16))) ok = false;
        if (release(reinterpret_cast<void*>(aa + 1))) ok = false;
        if (!release(b)) ok = false;
        else {
            if (release(b)) ok = false;
            void* reused = allocate(128);
            if (reused != b) ok = false;
            if (reused && !release(reused)) ok = false;
        }
        b = nullptr;
    }
    if (allocate(0) || allocate(static_cast<size_t>(-1)) || allocate(heap_capacity)) ok = false;
    if (release(nullptr) || release(reinterpret_cast<void*>(heap_base))) ok = false;
    if (a && !release(a)) ok = false;
    if (b && !release(b)) ok = false;
    if (c && !release(c)) ok = false;
    const HeapStats after = stats();
    if (before.capacity != after.capacity || before.free_bytes != after.free_bytes ||
        before.allocated_bytes != after.allocated_bytes || before.free_blocks != after.free_blocks ||
        before.allocated_blocks != after.allocated_blocks) ok = false;
    // Consume the entire free heap and verify exhaustion and coalescing.
    if (ok && after.free_blocks == 1 && after.allocated_blocks == 0) {
        void* all = allocate(after.free_bytes);
        if (!all) return false;
        if (allocate(1)) ok = false;
        if (!release(all)) ok = false;
        const HeapStats final = stats();
        if (final.free_bytes != before.free_bytes || final.free_blocks != 1 || final.allocated_blocks != 0) ok = false;
    }
    return ok;
}

} // namespace Memory
} // namespace YuanxiangOS
