#ifndef YUANXIANGOS_PLATFORM_AP_MULTI_MEMORY_PROBE_H
#define YUANXIANGOS_PLATFORM_AP_MULTI_MEMORY_PROBE_H

#if !defined(YUANXIANGOS_AP_MULTI_FIXTURE)
#error Multi-AP memory acceptance is restricted to the dedicated fixture
#endif

#include "ap_multi_loader_probe.h"
#include "ap_startup_slot_claims.h"

namespace YuanxiangOS::Platform::ApStartup::MultiMemoryProbe {

// Persistent BSP-owned registry, separate from the single-AP fixture.
// This acceptance stage never publishes any resource or sends an IPI.
inline StartupSlotClaims claims{};
inline bool attempted = false;
inline uint32_t acquiring_id = 0;

inline bool valid_payload(uint32_t index) {
    if (index >= SlotCount) return false;
    const uintptr_t address = SlotBase + index * SlotBytes;
    return SlotPayload::valid_page(reinterpret_cast<const volatile uint8_t*>(address), index);
}

inline bool all_payloads_valid() {
    for (uint32_t i = 0; i < SlotCount; ++i)
        if (!valid_payload(i)) return false;
    return true;
}

inline bool acquire_loaded_slot(const MemoryView& view, uint32_t address) {
    const auto* slot = claims.slot(acquiring_id);
    if (!slot || slot->address != address ||
        reinterpret_cast<uintptr_t>(__ap_boot_page_start) != SlotBase ||
        reinterpret_cast<uintptr_t>(__ap_boot_page_end) != SlotEnd ||
        !valid_payload(acquiring_id - 1)) return false;
    // Loader ownership is specific to this isolated ELF segment. The
    // boot-memory probe independently validates firmware RAM, exclusions,
    // writable supervisor identity mapping and the unmapped zero page.
    return claims.acquire(acquiring_id, slot->apic_id, address, view, true);
}

inline bool acquire_all() {
    for (uint32_t id = 1; id <= claims.count(); ++id) {
        const auto* slot = claims.slot(id);
        acquiring_id = id;
        const auto observation = BootMemoryProbe::inspect(slot->address, acquire_loaded_slot);
        acquiring_id = 0;
        const auto* claim = claims.get(id);
        if (observation.result != BootMemoryProbe::Result::CandidateFound ||
            observation.address != slot->address || !claim ||
            claim->state() != ClaimState::Claimed || claim->address() != slot->address ||
            claim->vector() != slot->vector) return false;
    }
    return true;
}

inline bool release_all() {
    bool ok = true;
    for (uint32_t id = 1; id <= claims.count(); ++id) {
        const auto* claim = claims.get(id);
        if (claim->state() == ClaimState::Claimed) {
            if (!claims.release_unpublished(id, claims.slot(id)->apic_id, valid_payload(id - 1)))
                ok = false;
        } else if (claim->state() != ClaimState::Empty) {
            ok = false;
        }
    }
    return ok;
}

inline uint8_t pattern(uint32_t index, uint32_t offset, uint32_t pass) {
    const uint8_t mask = pass ? 0x55u : 0xAAu;
    return static_cast<uint8_t>(SlotPayload::expected_byte(index, offset) ^ mask);
}

inline bool test_claimed_pages() {
    // Validate every claim and reject accidental PMM ownership before
    // writing anything. Unused loader pages must remain unchanged.
    for (uint32_t id = 1; id <= claims.count(); ++id) {
        const auto* slot = claims.slot(id);
        const auto* claim = claims.get(id);
        if (!claim || claim->state() != ClaimState::Claimed ||
            claim->address() != slot->address || !valid_payload(id - 1) ||
            Memory::PhysicalMemory::release(slot->address, 1)) return false;
    }
    bool ok = true;
    // Hold independent modified payloads simultaneously, so accidental
    // cross-slot aliasing cannot pass a sequential single-page test.
    for (uint32_t pass = 0; pass < 2; ++pass) {
        for (uint32_t id = 1; id <= claims.count(); ++id) {
            auto* page = reinterpret_cast<volatile uint8_t*>(uintptr_t(claims.slot(id)->address));
            for (uint32_t i = 0; i < SlotBytes; ++i) page[i] = pattern(id - 1, i, pass);
        }
        asm volatile("" ::: "memory");
        for (uint32_t index = 0; index < SlotCount; ++index) {
            const auto* page = reinterpret_cast<const volatile uint8_t*>(uintptr_t(SlotBase + index * SlotBytes));
            for (uint32_t i = 0; i < SlotBytes; ++i) {
                const uint8_t expected = index < claims.count() ? pattern(index, i, pass) : SlotPayload::expected_byte(index, i);
                if (page[i] != expected) ok = false;
            }
        }
        if (!ok) break;
    }
    // Restore every claimed page even when pattern verification fails.
    for (uint32_t id = 1; id <= claims.count(); ++id) {
        auto* page = reinterpret_cast<volatile uint8_t*>(uintptr_t(claims.slot(id)->address));
        for (uint32_t i = 0; i < SlotBytes; ++i) page[i] = SlotPayload::expected_byte(id - 1, i);
    }
    asm volatile("" ::: "memory");
    return ok && all_payloads_valid();
}

enum class Result : uint8_t { Denied, NoAuxiliaryCpu, Passed, Failed };

inline Result run(bool authorized, bool loader_verified) {
    if (!authorized || !loader_verified || attempted ||
        Boot::state().firmware_bits != 0 || Boot::state().boot_services_active ||
        CpuTopology::status() != CpuTopology::Status::Ready) return Result::Denied;
    attempted = true;
    if (!claims.initialize(CpuTopology::runtime_table()) || !all_payloads_valid())
        return Result::Failed;
    if (!claims.count()) return Result::NoAuxiliaryCpu;
    const auto before = Memory::PhysicalMemory::stats();
    bool ok = acquire_all();
    if (ok) ok = test_claimed_pages();
    if (!release_all()) ok = false;
    const auto after = Memory::PhysicalMemory::stats();
    if (before.total_pages != after.total_pages || before.free_pages != after.free_pages ||
        before.reserved_pages != after.reserved_pages || before.allocated_pages != after.allocated_pages ||
        Memory::VirtualMemory::translate(Memory::VirtualMemory::kernel_directory(), 0).present ||
        CpuTopology::runtime_table().online_count() != 1 || !all_payloads_valid()) ok = false;
    return ok ? Result::Passed : Result::Failed;
}

}
#endif
