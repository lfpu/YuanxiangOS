#ifndef YUANXIANGOS_PLATFORM_SMP_TLB_FIXTURE_H
#define YUANXIANGOS_PLATFORM_SMP_TLB_FIXTURE_H

#if !defined(YUANXIANGOS_SMP_FIXTURE)
#error SMP TLB acceptance is fixture-only
#endif

#include "../memory/virtual_memory.h"
#include "../memory/physical_memory.h"
#include "../memory/address_space_activity.h"
#include "../memory/tlb_leaf_transition.h"
#include "../sync/atomic.h"

namespace YuanxiangOS::Platform::SmpFixture::TlbAcceptance {

constexpr uintptr_t Address = Memory::Paging64::UserStart;
constexpr uint64_t OldValue = 0x47524150484F4C44ULL;
constexpr uint64_t NewValue = 0x47524150484E4557ULL;

enum class Stage : uint32_t { Idle, Enter, Invalidate, Leave, Complete, Aborted };
inline Sync::AtomicU32 stage_value;
inline Sync::AtomicU32 entered_mask;
inline Sync::AtomicU32 invalidated_mask;
inline Sync::AtomicU32 departed_mask;
inline Memory::AddressSpace space{};
inline Memory::Smp::AddressSpaceActivity activity;
inline Memory::Smp::AddressSpaceActivity::Invalidation transaction{};
inline uintptr_t original_directory = 0;
inline uintptr_t old_frame = 0;
inline uintptr_t new_frame = 0;
inline uint64_t* leaf_entry = nullptr;
inline uint64_t expected_leaf = 0;
inline uint32_t participants = 0;
inline Memory::PhysicalMemoryStats allocation_baseline{};
inline Memory::PhysicalMemoryStats allocation_prepared{};

inline Stage stage() noexcept {
    return static_cast<Stage>(stage_value.load_acquire());
}

inline uintptr_t current_directory() noexcept {
    uintptr_t result;
    asm volatile("mov %%cr3, %0" : "=r"(result) :: "memory");
    return result;
}

inline bool supported_paging() noexcept {
    uintptr_t cr4;
    asm volatile("mov %%cr4, %0" : "=r"(cr4));
    // No five-level paging, PCID or SMAP in this restricted fixture.
    return !(cr4 & ((1ULL << 12) | (1ULL << 17) | (1ULL << 21)));
}

inline void switch_directory(uintptr_t directory) noexcept {
    asm volatile("mov %0, %%cr3" :: "r"(directory) : "memory");
}

inline uint64_t read_value() noexcept {
    return *reinterpret_cast<const volatile uint64_t*>(Address);
}

inline uint64_t* resolve_leaf(uintptr_t directory) noexcept {
    using namespace Memory::Paging64;
    constexpr uint32_t shifts[] = {ShiftL4, ShiftL3, ShiftL2};
    uintptr_t frame = directory;
    for (uint32_t shift : shifts) {
        if (!Memory::Smp::valid_frame(frame)) return nullptr;
        const auto* table = reinterpret_cast<const uint64_t*>(frame);
        const uint64_t entry = __atomic_load_n(&table[index(Address, shift)], __ATOMIC_ACQUIRE);
        if ((entry & (Present | User)) != (Present | User) || (entry & LargePage)) return nullptr;
        frame = entry & AddressMask;
    }
    if (!Memory::Smp::valid_frame(frame)) return nullptr;
    return &reinterpret_cast<uint64_t*>(frame)[index(Address, ShiftL1)];
}

// BSP only. No other CPU may access this directory before Enter is published.
// A failed preparation deliberately retains any allocated resources.
inline bool prepare(uintptr_t root, uint32_t count) noexcept {
    if (stage() != Stage::Idle || space.directory || old_frame || new_frame ||
        !count || count > Memory::Smp::MaxCpus || !supported_paging() ||
        current_directory() != root || root != Memory::VirtualMemory::kernel_directory()) return false;
    original_directory = root;
    participants = (1u << count) - 1u;
    allocation_baseline = Memory::PhysicalMemory::stats();
    old_frame = Memory::PhysicalMemory::allocate();
    new_frame = Memory::PhysicalMemory::allocate();
    if (!Memory::Smp::valid_frame(old_frame) || !Memory::Smp::valid_frame(new_frame) ||
        old_frame == new_frame) return false;
    auto* old_data = reinterpret_cast<volatile uint64_t*>(old_frame);
    auto* new_data = reinterpret_cast<volatile uint64_t*>(new_frame);
    for (uint32_t i = 0; i < Memory::PageSize / sizeof(uint64_t); ++i) {
        old_data[i] = OldValue;
        new_data[i] = NewValue;
    }
    if (!Memory::VirtualMemory::create(space) ||
        !Memory::VirtualMemory::map(space, Address, old_frame, false)) return false;
    leaf_entry = resolve_leaf(space.directory);
    if (!leaf_entry) return false;
    expected_leaf = __atomic_load_n(leaf_entry, __ATOMIC_ACQUIRE);
    uint64_t replacement = 0;
    if (!Memory::Smp::encode_leaf_replacement(expected_leaf, old_frame, new_frame, replacement)) return false;
    if (!activity.initialize(space.directory) ||
        !Memory::VirtualMemory::fixture_reserve_shared(space)) return false;
    allocation_prepared = Memory::PhysicalMemory::stats();
    // Two data frames, one PML4 and three private lower-level tables.
    constexpr uint32_t FixturePages = 6;
    if (allocation_baseline.free_pages < FixturePages ||
        allocation_prepared.free_pages != allocation_baseline.free_pages - FixturePages ||
        allocation_prepared.allocated_pages != allocation_baseline.allocated_pages + FixturePages ||
        allocation_prepared.total_pages != allocation_baseline.total_pages ||
        allocation_prepared.reserved_pages != allocation_baseline.reserved_pages) return false;
    stage_value.store_release(static_cast<uint32_t>(Stage::Enter));
    return true;
}

// Owner CPU only. Reserve membership before CR3 activation, then actually
// read the old page through its virtual address to populate translation state.
inline bool enter(uint32_t id) noexcept {
    if (id >= Memory::Smp::MaxCpus || stage() != Stage::Enter ||
        !(participants & (1u << id)) || !supported_paging() ||
        current_directory() != original_directory || !activity.reserve_cpu(id)) return false;
    switch_directory(space.directory);
    if (current_directory() != space.directory || read_value() != OldValue) return false;
    entered_mask.fetch_or_acq_rel(1u << id);
    return true;
}

// BSP only. All participants must have completed their actual old-page read.
inline bool begin() noexcept {
    if (stage() != Stage::Enter || entered_mask.load_acquire() != participants ||
        current_directory() != space.directory) return false;
    if (!activity.begin_invalidation(transaction) || transaction.targets != participants ||
        transaction.directory != space.directory) return false;
    if (!Memory::Smp::replace_leaf(leaf_entry, expected_leaf, old_frame, new_frame)) return false;
    stage_value.store_release(static_cast<uint32_t>(Stage::Invalidate));
    return true;
}

// Owner CPU or its private interrupt handler. No locks or allocator calls.
// Completion is published only after executing INVLPG and reading the new page.
inline bool invalidate_local(uint32_t id, uintptr_t directory, uintptr_t address) noexcept {
    if (id >= Memory::Smp::MaxCpus || stage() != Stage::Invalidate ||
        directory != space.directory || address != Address ||
        !(participants & (1u << id)) || !(entered_mask.load_acquire() & (1u << id)) ||
        (invalidated_mask.load_acquire() & (1u << id)) || current_directory() != directory) return false;
    asm volatile("invlpg (%0)" :: "r"(address) : "memory");
    if (read_value() != NewValue) return false;
    invalidated_mask.fetch_or_acq_rel(1u << id);
    return true;
}

// BSP records verified owner execution, never an ICR delivery-idle result.
// For remote targets, the caller must first prove mailbox completion and EOI.
inline bool record_completion(uint32_t id) noexcept {
    if (id >= Memory::Smp::MaxCpus || stage() != Stage::Invalidate ||
        !(invalidated_mask.load_acquire() & (1u << id))) return false;
    return activity.acknowledge(id, transaction.directory, transaction.generation);
}

inline bool finish() noexcept {
    if (stage() != Stage::Invalidate || invalidated_mask.load_acquire() != participants ||
        !activity.finish_invalidation(transaction.generation)) return false;
    stage_value.store_release(static_cast<uint32_t>(Stage::Leave));
    return true;
}

// Owner CPU only. CR3 restoration precedes removal from active membership.
inline bool leave(uint32_t id) noexcept {
    if (id >= Memory::Smp::MaxCpus || stage() != Stage::Leave ||
        !(invalidated_mask.load_acquire() & (1u << id)) ||
        current_directory() != space.directory) return false;
    switch_directory(original_directory);
    if (current_directory() != original_directory || !activity.release_cpu(id)) return false;
    departed_mask.fetch_or_acq_rel(1u << id);
    return true;
}

// Failure recovery restores the local kernel directory but never releases
// activity membership or resources belonging to an incomplete transaction.
inline void restore_after_failure() noexcept {
    if (original_directory && space.directory && current_directory() == space.directory)
        switch_directory(original_directory);
}

inline void abort() noexcept {
    stage_value.store_release(static_cast<uint32_t>(Stage::Aborted));
    restore_after_failure();
}

// BSP only, after all participants have restored CR3 and left membership.
// Destroy private page tables before separately releasing fixture data frames.
inline bool reclaim() noexcept {
    if (stage() != Stage::Leave || departed_mask.load_acquire() != participants ||
        current_directory() != original_directory || !activity.retire()) return false;
    // External activity retirement above proves complete departure and
    // acknowledgment. Only now release the production registry reservation.
    if (!Memory::VirtualMemory::fixture_release_shared(space) ||
        !Memory::VirtualMemory::destroy(space)) return false;
    if (!Memory::PhysicalMemory::release(old_frame)) return false;
    old_frame = 0;
    if (!Memory::PhysicalMemory::release(new_frame)) return false;
    new_frame = 0;
    leaf_entry = nullptr;
    const auto after = Memory::PhysicalMemory::stats();
    if (after.free_pages != allocation_baseline.free_pages ||
        after.allocated_pages != allocation_baseline.allocated_pages ||
        after.total_pages != allocation_baseline.total_pages ||
        after.reserved_pages != allocation_baseline.reserved_pages) return false;
    stage_value.store_release(static_cast<uint32_t>(Stage::Complete));
    return true;
}

}
#endif
