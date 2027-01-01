#ifndef YUANXIANGOS_MEMORY_TLB_LEAF_TRANSITION_H
#define YUANXIANGOS_MEMORY_TLB_LEAF_TRANSITION_H

#include "paging64.h"

namespace YuanxiangOS::Memory::Smp {

// Pure encoding policy for a restricted private 4 KiB mapping transition.
// The caller must separately prove frame ownership, page-table ownership,
// active CPU membership and the required shootdown lifecycle.
constexpr uint64_t Accessed = 1ULL << 5;
constexpr uint64_t Dirty = 1ULL << 6;
constexpr uint64_t Global = 1ULL << 8;
constexpr uint64_t HardwareMutable = Accessed | Dirty;
constexpr uint64_t SupportedLeafFlags = Paging64::Present | Paging64::Writable |
    Paging64::User | HardwareMutable | Paging64::NoExecute;

constexpr bool valid_frame(uintptr_t address) noexcept {
    return address >= 0x100000ULL && address < Paging64::PhysicalLimit &&
           Paging64::aligned(address);
}

constexpr bool valid_test_address(uintptr_t address) noexcept {
    return Paging64::user_address(address) && Paging64::aligned(address);
}

// Preserve access permissions and NX. Clear old accessed/dirty bits so
// the accounting of the replacement frame begins independently.
// Reject Global, PAT, cache attributes and unexpected software flags.
inline bool encode_leaf_replacement(uint64_t observed, uintptr_t old_frame,
                                    uintptr_t new_frame, uint64_t& replacement) noexcept {
    if (!valid_frame(old_frame) || !valid_frame(new_frame) || old_frame == new_frame) return false;
    if ((observed & Paging64::AddressMask) != old_frame) return false;
    if ((observed & (Paging64::Present | Paging64::User)) !=
        (Paging64::Present | Paging64::User)) return false;
    if (observed & ~(Paging64::AddressMask | SupportedLeafFlags)) return false;
    replacement = new_frame | (observed & SupportedLeafFlags & ~HardwareMutable);
    return true;
}

// Compare/exchange must account for concurrent hardware A/D-bit updates.
// A changed physical frame or permission set is never silently accepted.
// This operation changes only a leaf; it does not invalidate any TLB,
// release any physical frame or establish exclusive ownership.
inline bool replace_leaf(uint64_t* entry, uint64_t expected_leaf,
                         uintptr_t old_frame, uintptr_t new_frame) noexcept {
    if (!entry || (reinterpret_cast<uintptr_t>(entry) & 7u)) return false;
    uint64_t observed = __atomic_load_n(entry, __ATOMIC_ACQUIRE);
    for (uint32_t attempt = 0; attempt < 8; ++attempt) {
        if ((observed & ~HardwareMutable) != (expected_leaf & ~HardwareMutable)) return false;
        uint64_t replacement = 0;
        if (!encode_leaf_replacement(observed, old_frame, new_frame, replacement)) return false;
        if (__atomic_compare_exchange_n(entry, &observed, replacement, false,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return true;
    }
    return false;
}

static_assert(__atomic_always_lock_free(sizeof(uint64_t), nullptr));

}
#endif
