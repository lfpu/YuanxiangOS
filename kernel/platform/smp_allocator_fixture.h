#ifndef YUANXIANGOS_PLATFORM_SMP_ALLOCATOR_FIXTURE_H
#define YUANXIANGOS_PLATFORM_SMP_ALLOCATOR_FIXTURE_H

#if !defined(YUANXIANGOS_SMP_FIXTURE)
#error SMP allocator acceptance is fixture-only
#endif

#include "smp_work_gate.h"
#include "cpu_local_access64.h"
#include "../memory/physical_memory.h"
#include "../memory/kernel_heap.h"
#include "../memory/virtual_memory.h"
#include "../sync/irq_spinlock.h"

namespace YuanxiangOS::Platform::SmpFixture::AllocatorAcceptance {
namespace M=Memory;
constexpr uint32_t Rounds=1000;
constexpr uint32_t Slots=4;
constexpr uint32_t MaxCpus=CpuRuntime::MaxRuntimeCpus;
constexpr uint32_t PollLimit=100000000u;
constexpr uint64_t Seed=0x4752415048414c4cULL;

struct Allocation {
    uintptr_t page=0;
    uint32_t pages=0;
    void* heap=nullptr;
    size_t bytes=0;
    uint64_t token=0;
};
struct alignas(64) Cpu {
    Allocation slots[Slots]{};
    uint32_t apic_id=0;
    uint32_t rounds=0;
    uint32_t allocations=0;
    uint32_t releases=0;
};
inline Cpu cpus[MaxCpus];
inline Sync::SpinLock registry_lock;
inline Sync::AtomicU32 arrived;
inline Sync::AtomicU32 finished;
inline Sync::AtomicU32 failed;
inline uint32_t participants=0;
inline uintptr_t directory=0;
inline M::PhysicalMemoryStats physical_before{};
inline M::HeapStats heap_before{};

inline bool overlap(uintptr_t a,size_t a_size,uintptr_t b,size_t b_size) noexcept {
    if (!a || !b || !a_size || !b_size) return false;
    return a<=b ? b-a<a_size : a-b<b_size;
}
inline bool owner_matches(uint32_t id) noexcept {
    const auto identity=CpuLocal::current_identity();
    return id<participants && identity.valid && identity.id==cpus[id].apic_id &&
           M::VirtualMemory::active_directory()==directory;
}
inline bool wait_mask(const Sync::AtomicU32& mask,uint32_t expected,uint32_t id,const WorkGate& gate) noexcept {
    for (uint32_t i=0;i<PollLimit;++i) {
        if (failed.load_acquire() || !gate.permitted(id)) return false;
        if (mask.load_acquire()==expected) return true;
        Sync::cpu_relax();
    }
    failed.store_release(1);
    return false;
}
inline bool same(const M::PhysicalMemoryStats& a,const M::PhysicalMemoryStats& b) noexcept {
    return a.total_pages==b.total_pages && a.free_pages==b.free_pages &&
           a.allocated_pages==b.allocated_pages && a.reserved_pages==b.reserved_pages;
}
inline bool same(const M::HeapStats& a,const M::HeapStats& b) noexcept {
    return a.capacity==b.capacity && a.free_bytes==b.free_bytes &&
           a.allocated_bytes==b.allocated_bytes && a.allocated_blocks==b.allocated_blocks &&
           a.free_blocks==b.free_blocks;
}
inline bool prepare(const CpuRuntime::Table& table,uintptr_t root) noexcept {
    if (participants || !table.count() || table.count()>MaxCpus ||
        M::VirtualMemory::active_directory()!=root || !M::PhysicalMemory::ready() ||
        !M::KernelHeap::ready()) return false;
    for (uint32_t id=0;id<table.count();++id) {
        const auto* entry=table.get(id);
        if (!entry || entry->logical_id!=id) return false;
        cpus[id].apic_id=entry->apic_id;
    }
    participants=table.count();
    directory=root;
    return true;
}

// Allocation calls occur outside the fixture registry lock, so allocator
// operations on distinct CPUs genuinely contend on the production locks.
inline bool publish(uint32_t id,uint32_t slot,const Allocation& value) noexcept {
    Sync::IrqSpinGuard guard(registry_lock);
    auto& target=cpus[id].slots[slot];
    if (target.page || target.heap || !value.page || !value.heap) return false;
    const uintptr_t heap=reinterpret_cast<uintptr_t>(value.heap);
    const size_t page_bytes=size_t(value.pages)*M::PageSize;
    if (overlap(value.page,page_bytes,heap,value.bytes)) return false;
    for (uint32_t other=0;other<participants;++other) {
        for (const auto& existing:cpus[other].slots) {
            const uintptr_t existing_heap=reinterpret_cast<uintptr_t>(existing.heap);
            const size_t existing_pages=size_t(existing.pages)*M::PageSize;
            if (overlap(value.page,page_bytes,existing.page,existing_pages) ||
                overlap(heap,value.bytes,existing_heap,existing.bytes) ||
                overlap(value.page,page_bytes,existing_heap,existing.bytes) ||
                overlap(heap,value.bytes,existing.page,existing_pages)) return false;
        }
    }
    target=value;
    return true;
}
inline void fill(const Allocation& value) noexcept {
    auto* page=reinterpret_cast<volatile uint64_t*>(value.page);
    for (size_t i=0;i<size_t(value.pages)*M::PageSize/8;++i) page[i]=value.token^i;
    auto* heap=static_cast<volatile uint8_t*>(value.heap);
    for (size_t i=0;i<value.bytes;++i) heap[i]=static_cast<uint8_t>(value.token+i*37u);
}
inline bool check(const Allocation& value) noexcept {
    const auto* page=reinterpret_cast<const volatile uint64_t*>(value.page);
    for (size_t i=0;i<size_t(value.pages)*M::PageSize/8;++i)
        if (page[i]!=(value.token^i)) return false;
    const auto* heap=static_cast<const volatile uint8_t*>(value.heap);
    for (size_t i=0;i<value.bytes;++i)
        if (heap[i]!=static_cast<uint8_t>(value.token+i*37u)) return false;
    return true;
}

inline bool unpublish(uint32_t id,uint32_t slot,Allocation& value) noexcept {
    Sync::IrqSpinGuard guard(registry_lock);
    auto& target=cpus[id].slots[slot];
    if (!target.page || !target.heap) return false;
    value=target;
    target={};
    return true;
}

inline bool valid_stats() noexcept {
    const auto p=M::PhysicalMemory::stats();
    const auto h=M::KernelHeap::stats();
    return uint64_t(p.free_pages)+p.reserved_pages+p.allocated_pages==p.total_pages &&
           h.capacity==heap_before.capacity && h.free_bytes<=h.capacity &&
           h.allocated_bytes<=h.capacity-h.free_bytes;
}

inline bool fail() noexcept {
    failed.store_release(1);
    return false;
}

// Each CPU independently allocates and frees production PMM and Heap
// resources. No fixture lock is held across an allocator call.
inline bool execute(uint32_t id,const WorkGate& gate) noexcept {
    if (!owner_matches(id) || !gate.permitted(id)) return fail();
    auto& cpu=cpus[id];
    const uint32_t mask=(1u<<participants)-1u;
    const uint32_t bit=1u<<id;
    const auto read_if=[]() noexcept {
        uintptr_t flags;
        asm volatile("pushfq; popq %0" : "=r"(flags) :: "memory");
        return bool(flags&0x200u);
    };
    const bool initial_if=read_if();
    if (initial_if!=(id==0)) return fail();
    // BSP captures the baseline after startup and all earlier fixture
    // preparation. Release/acquire arrival publishes the snapshot.
    if (!id) {
        physical_before=M::PhysicalMemory::stats();
        heap_before=M::KernelHeap::stats();
        if (physical_before.free_pages<participants*Slots*8u ||
            heap_before.free_bytes<participants*Slots*4096u) return fail();
    }
    arrived.fetch_or_acq_rel(bit);
    if (!wait_mask(arrived,mask,id,gate)) return fail();
    for (uint32_t round=0;round<Rounds;++round) {
        if (failed.load_acquire() || !gate.permitted(id) || !owner_matches(id)) return fail();
        for (uint32_t slot=0;slot<Slots;++slot) {
            Allocation value{};
            value.pages=1u+((round+slot+id)%4u);
            const uint32_t alignment=1u<<((round+slot)%3u);
            value.bytes=17u+((round*37u+slot*127u+id*53u)%2048u);
            value.token=Seed^(uint64_t(id)<<48)^(uint64_t(round)<<8)^slot;
            value.page=M::PhysicalMemory::allocate(value.pages,alignment);
            value.heap=M::KernelHeap::allocate(value.bytes);
            if (!value.page || !value.heap ||
                (value.page&(uintptr_t(alignment)*M::PageSize-1u)) ||
                (reinterpret_cast<uintptr_t>(value.heap)&(M::KernelHeap::Alignment-1u)) ||
                !publish(id,slot,value)) return fail();
            // Probe invalid releases while the owner still holds the run.
            if (M::PhysicalMemory::release(value.page+1,value.pages) ||
                (value.pages>1 && M::PhysicalMemory::release(value.page,value.pages-1)) ||
                (value.pages>1 && M::PhysicalMemory::release(value.page+M::PageSize,value.pages-1)) ||
                M::KernelHeap::release(static_cast<uint8_t*>(value.heap)+1)) return fail();
            fill(value);
            ++cpu.allocations;
            if (read_if()!=initial_if) return fail();
        }
        // Interleave allocation lifetimes without serializing operations.
        for (uint32_t spin=0;spin<32;++spin) Sync::cpu_relax();
        if ((round%64u)==0 && !valid_stats()) return fail();
        for (uint32_t slot=0;slot<Slots;++slot) {
            const uint32_t index=(round&1u) ? Slots-1u-slot : slot;
            Allocation value{};
            // Registry slots are removed before releasing storage because
            // another CPU may immediately acquire the same address.
            // The owner must finish all reads/writes before this point.
            if (!check(cpu.slots[index]) || !unpublish(id,index,value)) return fail();
            if (!M::KernelHeap::release(value.heap) ||
                !M::PhysicalMemory::release(value.page,value.pages)) return fail();
            ++cpu.releases;
            if (read_if()!=initial_if) return fail();
        }
        ++cpu.rounds;
    }
    if (!owner_matches(id) || read_if()!=initial_if) return fail();
    finished.fetch_or_acq_rel(bit);
    return wait_mask(finished,mask,id,gate);
}

// BSP only, after all allocation workers have stopped accessing storage.
inline bool verify(uint32_t count) noexcept {
    if (!count || count!=participants || failed.load_acquire() ||
        finished.load_acquire()!=((1u<<count)-1u) ||
        M::VirtualMemory::active_directory()!=directory) return false;
    for (uint32_t id=0;id<count;++id) {
        const auto& cpu=cpus[id];
        if (cpu.rounds!=Rounds || cpu.allocations!=Rounds*Slots ||
            cpu.releases!=cpu.allocations) return false;
        for (const auto& slot:cpu.slots)
            if (slot.page || slot.heap || slot.pages || slot.bytes) return false;
    }
    return same(physical_before,M::PhysicalMemory::stats()) &&
           same(heap_before,M::KernelHeap::stats());
}

}
#endif
