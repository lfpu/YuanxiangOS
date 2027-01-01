#ifndef YUANXIANGOS_PLATFORM_AP_BOOT_FIXTURE_PAGE_H
#define YUANXIANGOS_PLATFORM_AP_BOOT_FIXTURE_PAGE_H

#if !defined(YUANXIANGOS_AP_STARTUP_FIXTURE)
#error AP boot fixture page must never be included in production
#endif

#include <stdint.h>
#include "ap_boot_memory_probe.h"
#include "ap_trampoline_claim.h"
#if defined(YUANXIANGOS_AP_MULTI_FIXTURE)
#include "ap_startup_slot_payload.h"
#endif

extern "C" uint8_t __ap_boot_page_start[];
extern "C" uint8_t __ap_boot_page_end[];

namespace YuanxiangOS::Platform::ApStartup::FixturePage {

constexpr uint32_t Address = 0x70000;
constexpr uint32_t Bytes = 4096;

struct Payload {
    uint8_t bytes[Bytes];
};

constexpr uint8_t expected_byte(uint32_t index) {
    return static_cast<uint8_t>(0xA5u ^ index ^ (index >> 8));
}

constexpr Payload make_payload() {
    Payload result{};
    for (uint32_t i = 0; i < Bytes; ++i) result.bytes[i] = expected_byte(i);
    return result;
}

// This header is intentionally included by exactly one translation unit.
// The file-backed ELF segment is loaded by GRUB, not initialized by this probe.
#if defined(YUANXIANGOS_AP_MULTI_FIXTURE)
__attribute__((section(".ap_boot_page"), aligned(4096), used))
static const SlotPayload::Payload loader_payload = SlotPayload::make_payload();
constexpr uint32_t LoaderRegionBytes = SlotPayload::TotalBytes;
#else
__attribute__((section(".ap_boot_page"), aligned(4096), used))
static const Payload loader_payload = make_payload();
constexpr uint32_t LoaderRegionBytes = Bytes;
#endif

inline bool verify_loader_payload() {
    const uintptr_t begin = reinterpret_cast<uintptr_t>(__ap_boot_page_start);
    const uintptr_t end = reinterpret_cast<uintptr_t>(__ap_boot_page_end);
    if (begin != Address || end != begin + LoaderRegionBytes) return false;
    const volatile uint8_t* page = reinterpret_cast<const volatile uint8_t*>(begin);
    for (uint32_t i = 0; i < Bytes; ++i) {
        if (page[i] != expected_byte(i)) return false;
    }
    return true;
}

// Persistent BSP-owned state. The dedicated ELF page remains reserved for
// this entire boot, even after releasing an unpublished logical claim.
inline TrampolineClaim dedicated_claim{};
inline bool write_test_attempted = false;

enum class MemoryTestResult : uint8_t {
    Denied,
    Passed,
    Quarantined
};

inline bool acquire_loaded_page(const MemoryView& view, uint32_t address) {
    if (address != Address || !verify_loader_payload()) return false;
    // Within this isolated fixture, the unique validated ELF load segment
    // establishes kernel ownership, while inspect() verifies firmware RAM,
    // boot exclusions and writable supervisor identity mapping. The PMM
    // independently excludes the entire first MiB from normal allocation.
    return dedicated_claim.claim(view, address, true);
}

inline MemoryTestResult test_write_restore(bool authorized) {
    if (!authorized || write_test_attempted || dedicated_claim.state() != ClaimState::Empty)
        return MemoryTestResult::Denied;
    write_test_attempted = true;
    const auto candidate = BootMemoryProbe::inspect(Address, acquire_loaded_page);
    if (candidate.result != BootMemoryProbe::Result::CandidateFound ||
        dedicated_claim.state() != ClaimState::Claimed ||
        dedicated_claim.address() != Address || dedicated_claim.vector() != 0x70)
        return MemoryTestResult::Denied;

    const auto before = Memory::PhysicalMemory::stats();
    // A kernel-owned low page is not a general PMM allocation.
    if (Memory::PhysicalMemory::release(Address, 1)) {
        dedicated_claim.quarantine();
        return MemoryTestResult::Quarantined;
    }
    volatile uint8_t* page = reinterpret_cast<volatile uint8_t*>(uintptr_t(Address));
    bool ok = true;
    // Two complementary full-page patterns; never execute these bytes.
    for (uint32_t pass = 0; pass < 2; ++pass) {
        const uint8_t mask = pass ? 0x55u : 0xAAu;
        for (uint32_t i = 0; i < Bytes; ++i)
            page[i] = static_cast<uint8_t>(expected_byte(i) ^ mask);
        asm volatile("" ::: "memory");
        for (uint32_t i = 0; i < Bytes; ++i)
            if (page[i] != static_cast<uint8_t>(expected_byte(i) ^ mask)) ok = false;
    }
    // Always restore the original loader payload, including validation failures.
    for (uint32_t i = 0; i < Bytes; ++i) page[i] = expected_byte(i);
    asm volatile("" ::: "memory");
    if (!verify_loader_payload()) ok = false;
    const auto after = Memory::PhysicalMemory::stats();
    if (before.total_pages != after.total_pages || before.free_pages != after.free_pages ||
        before.reserved_pages != after.reserved_pages || before.allocated_pages != after.allocated_pages) ok = false;
    if (Memory::VirtualMemory::translate(Memory::VirtualMemory::kernel_directory(), 0).present) ok = false;
    if (!ok || !dedicated_claim.release_unpublished()) {
        dedicated_claim.quarantine();
        return MemoryTestResult::Quarantined;
    }
    return MemoryTestResult::Passed;
}

}
#endif
