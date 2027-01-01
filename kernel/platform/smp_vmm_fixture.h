#ifndef YUANXIANGOS_PLATFORM_SMP_VMM_FIXTURE_H
#define YUANXIANGOS_PLATFORM_SMP_VMM_FIXTURE_H

#if !defined(YUANXIANGOS_SMP_FIXTURE)
#error SMP VMM acceptance is fixture-only
#endif

#include "smp_work_gate.h"
#include "cpu_local_access64.h"
#include "../memory/virtual_memory.h"
#include "../memory/physical_memory.h"
#include "../memory/paging64.h"
#include "../sync/atomic.h"
#include "../process/user_memory.h"

namespace YuanxiangOS::Platform::SmpFixture::VmmAcceptance {
namespace M = Memory;
constexpr uint32_t Rounds = 128;
constexpr uint32_t MaxCpus = CpuRuntime::MaxRuntimeCpus;
constexpr uint32_t PollLimit = 100000000u;
constexpr uintptr_t Address = M::Paging64::UserStart;
constexpr uintptr_t FarAddress = Address + 0x40000000ULL;
constexpr uintptr_t CrossTableAddress = Address + 0x200000ULL;
constexpr uint64_t Seed = 0x4752415048564d4dULL;

struct alignas(64) Cpu {
    uint32_t apic_id = 0;
    uint32_t rounds = 0;
    M::AddressSpace space{};
};
inline Cpu cpus[MaxCpus];
inline uint32_t participants = 0;
inline uintptr_t directory = 0;
inline M::PhysicalMemoryStats baseline{};
inline Sync::AtomicU32 arrived;
inline Sync::AtomicU32 finished;
inline Sync::AtomicU32 failed;

// A separate, immutable address-space handle is published to all CPUs.
// BSP alone creates and destroys it, outside the concurrent access window.
inline M::AddressSpace contested_space{};
inline uintptr_t contested_frame = 0;
inline Sync::AtomicU32 contested_ready;
inline Sync::AtomicU32 contested_attempted;
inline Sync::AtomicU32 contested_winner;
inline Sync::AtomicU32 contested_departed;
inline Sync::AtomicU32 contested_complete;
inline uint32_t contested_rejections[MaxCpus]{};
inline uint32_t contested_successes[MaxCpus]{};
inline uint32_t copy_rejections[MaxCpus]{};
inline uint32_t copy_rounds[MaxCpus]{};

inline bool prepare(const CpuRuntime::Table& table, uintptr_t root) noexcept {
    if (participants || !table.count() || table.count() > MaxCpus ||
        M::VirtualMemory::active_directory() != root) return false;
    for (uint32_t id=0; id<table.count(); ++id) {
        const auto* entry = table.get(id);
        if (!entry || entry->logical_id != id) return false;
        cpus[id].apic_id = entry->apic_id;
    }
    participants = table.count();
    directory = root;
    return true;
}

inline bool fail() noexcept {
    failed.store_release(1);
    return false;
}
inline bool wait_mask(const Sync::AtomicU32& mask, uint32_t expected,
                      uint32_t id, const WorkGate& gate) noexcept {
    for (uint32_t i=0; i<PollLimit; ++i) {
        if (failed.load_acquire() || !gate.permitted(id)) return false;
        if (mask.load_acquire() == expected) return true;
        Sync::cpu_relax();
    }
    return fail();
}
inline bool same(const M::PhysicalMemoryStats& a, const M::PhysicalMemoryStats& b) noexcept {
    return a.total_pages == b.total_pages && a.free_pages == b.free_pages &&
           a.allocated_pages == b.allocated_pages && a.reserved_pages == b.reserved_pages;
}
inline bool mapping_matches(uintptr_t root, uintptr_t address, uintptr_t physical,
                            bool writable) noexcept {
    const auto mapping = M::VirtualMemory::translate(root, address);
    return mapping.present && mapping.user && mapping.writable == writable &&
           mapping.physical == physical;
}

// Exercise real simultaneous activation attempts on one private directory.
// The winning CPU retains CR3 until every losing CPU has attempted the
// prohibited operations. No fixture lock serializes production API calls.
inline bool execute_contention(uint32_t id, const WorkGate& gate) noexcept {
    const uint32_t mask = (1u << participants)-1u;
    const uint32_t bit = 1u << id;
    if (!id) {
        contested_frame = M::PhysicalMemory::allocate();
        if (!contested_frame || !M::VirtualMemory::create(contested_space)) return fail();
        *reinterpret_cast<volatile uint64_t*>(contested_frame) = Seed;
        if (!M::VirtualMemory::map(contested_space, Address, contested_frame, true)) return fail();
        contested_ready.store_release(1);
    }
    if (!wait_mask(contested_ready, 1, id, gate)) return false;
    const uintptr_t target = contested_space.directory;
    const bool won = M::VirtualMemory::activate(contested_space);
    if (won) {
        if (contested_winner.exchange_acq_rel(id+1) != 0) {
            M::VirtualMemory::activate_kernel();
            return fail();
        }
        ++contested_successes[id];
        if (M::VirtualMemory::active_directory() != target ||
            *reinterpret_cast<volatile uint64_t*>(Address) != Seed) {
            M::VirtualMemory::activate_kernel();
            return fail();
        }
        *reinterpret_cast<volatile uint64_t*>(Address) = Seed+1;
    } else {
        // The winner cannot leave until all attempts have completed.
        // Use a vacant address to distinguish ownership rejection from
        // ordinary duplicate-map rejection. Every failed unmap must also
        // clear its physical-frame output parameter.
        uintptr_t released = contested_frame;
        if (M::VirtualMemory::active_directory() != directory ||
            M::VirtualMemory::activate(contested_space) ||
            M::VirtualMemory::map(contested_space, FarAddress, contested_frame, true) ||
            M::VirtualMemory::unmap(contested_space, Address, released) || released ||
            M::VirtualMemory::destroy(contested_space) ||
            !mapping_matches(target, Address, contested_frame, true) ||
            M::VirtualMemory::translate(target, FarAddress).present) return fail();
        contested_rejections[id] = 4;
        // Remote hardware ownership must also exclude kernel user-copy
        // requests. Rejected copies leave the destination unchanged.
        uint64_t output = 0x1122334455667788ULL;
        const uint64_t input = 0x8877665544332211ULL;
        if (Process::UserMemory::copy_from_user(contested_space, &output, Address, sizeof(output)) ||
            output != 0x1122334455667788ULL ||
            Process::UserMemory::copy_to_user(contested_space, Address, &input, sizeof(input))) return fail();
        copy_rejections[id] = 2;
    }
    contested_attempted.fetch_or_acq_rel(bit);
    const bool attempts_complete = wait_mask(contested_attempted, mask, id, gate);
    // Always restore the original directory on the winning CPU, including
    // failure paths. Never reclaim on incomplete participant proof.
    if (won) M::VirtualMemory::activate_kernel();
    if (!attempts_complete || M::VirtualMemory::active_directory() != directory) return fail();
    contested_departed.fetch_or_acq_rel(bit);
    if (!wait_mask(contested_departed, mask, id, gate)) return false;
    if (!id) {
        const uint32_t winner = contested_winner.load_acquire();
        if (!winner || winner > participants ||
            *reinterpret_cast<volatile uint64_t*>(contested_frame) != Seed+1) return fail();
        // Prove that ownership can be reacquired after the previous CPU
        // has restored CR3 and published departure.
        if (!M::VirtualMemory::activate(contested_space)) return fail();
        const bool good = M::VirtualMemory::active_directory() == target &&
            *reinterpret_cast<volatile uint64_t*>(Address) == Seed+1;
        M::VirtualMemory::activate_kernel();
        if (!good || M::VirtualMemory::active_directory() != directory) return fail();
        uintptr_t released = 0;
        if (!M::VirtualMemory::unmap(contested_space, Address, released) ||
            released != contested_frame || !M::VirtualMemory::destroy(contested_space) ||
            !M::PhysicalMemory::release(contested_frame)) return fail();
        contested_frame = 0;
        contested_complete.store_release(1);
    }
    return wait_mask(contested_complete, 1, id, gate);
}

// Exercise the real UserMemory interface across adjacent user pages.
// Validate the complete span before any write.
// Both the inactive and locally active address-space cases are covered.
inline bool verify_user_copy(M::AddressSpace& space, uintptr_t frame_a,
                             uintptr_t frame_b, uint64_t token) noexcept {
    namespace U = Process;
    constexpr uintptr_t next = Address + M::PageSize;
    constexpr uintptr_t cross = next - 4;
    const uint64_t input = token ^ 0x123456789abcdef0ULL;
    uint64_t output = 0;
    auto* tail = reinterpret_cast<volatile uint8_t*>(frame_a + M::PageSize - 4);
    auto* head = reinterpret_cast<volatile uint8_t*>(frame_b);
    for (uint32_t i=0; i<4; ++i) {
        tail[i] = 0x5a;
        head[i] = 0xa5;
    }
    // Missing second page: no partial write and no partial read.
    output = 0x1122334455667788ULL;
    if (U::UserMemory::copy_to_user(space, cross, &input, sizeof(input)) ||
        U::UserMemory::copy_from_user(space, &output, cross, sizeof(output)) ||
        output != 0x1122334455667788ULL) return false;
    for (uint32_t i=0; i<4; ++i) if (tail[i] != 0x5a) return false;
    // Alias a fixture-owned frame temporarily into an adjacent read-only
    // page. Never release the frame until all of its mappings are removed.
    if (!M::VirtualMemory::map(space, next, frame_b, false)) return false;
    if (U::UserMemory::copy_to_user(space, cross, &input, sizeof(input))) return false;
    for (uint32_t i=0; i<4; ++i)
        if (tail[i] != 0x5a || head[i] != 0xa5) return false;
    if (!U::UserMemory::copy_from_user(space, &output, cross, sizeof(output)) ||
        output != 0xa5a5a5a55a5a5a5aULL) return false;
    uintptr_t released = 0;
    if (!M::VirtualMemory::unmap(space, next, released) || released != frame_b ||
        !M::VirtualMemory::map(space, next, frame_b, true)) return false;
    if (!U::UserMemory::copy_to_user(space, cross, &input, sizeof(input)) ||
        !U::UserMemory::copy_from_user(space, &output, cross, sizeof(output)) || output != input) return false;
    // Check the physical backing directly, not only through a second copy.
    const auto* expected = reinterpret_cast<const uint8_t*>(&input);
    for (uint32_t i=0; i<4; ++i)
        if (tail[i] != expected[i] || head[i] != expected[i+4]) return false;
    if (U::UserMemory::copy_to_user(space, cross, &input, 0) ||
        U::UserMemory::copy_from_user(space, &output, cross, U::UserMemory::MaxCopyBytes+1) ||
        U::UserMemory::copy_from_user(space, &output, UINTPTR_MAX-3, sizeof(output)) ||
        U::UserMemory::copy_to_user(space, Address, nullptr, sizeof(input)) ||
        U::UserMemory::copy_from_user(space, nullptr, Address, sizeof(output))) return false;
    return M::VirtualMemory::unmap(space, next, released) && released == frame_b &&
           !M::VirtualMemory::translate(space.directory, next).present;
}

// Each CPU owns its address-space object throughout the entire operation.
// Independent spaces use identical virtual addresses and different frames.
// The real production VMM lock and PMM lock are exercised without a fixture
// lock around create/map/translate/unmap/destroy or CR3 operations.
inline bool execute(uint32_t id, const WorkGate& gate) noexcept {
    if (id >= participants || !gate.permitted(id)) return fail();
    const auto identity = CpuLocal::current_identity();
    if (!identity.valid || identity.id != cpus[id].apic_id ||
        M::VirtualMemory::active_directory() != directory) return fail();
    const auto get_if = []() noexcept {
        uintptr_t flags;
        asm volatile("pushfq; popq %0" : "=r"(flags) :: "memory");
        return bool(flags & 0x200u);
    };
    const bool initial_if = get_if();
    if (initial_if != (id == 0)) return fail();
    const uint32_t mask = (1u << participants)-1u;
    const uint32_t bit = 1u << id;
    if (!id) baseline = M::PhysicalMemory::stats();
    arrived.fetch_or_acq_rel(bit);
    if (!wait_mask(arrived, mask, id, gate)) return false;
    if (!execute_contention(id, gate) || get_if() != initial_if) return fail();
    auto& cpu = cpus[id];
    for (uint32_t round=0; round<Rounds; ++round) {
        if (failed.load_acquire() || !gate.permitted(id)) return fail();
        const uintptr_t a = M::PhysicalMemory::allocate();
        const uintptr_t b = M::PhysicalMemory::allocate();
        const uintptr_t c = M::PhysicalMemory::allocate();
        if (!a || !b || !c || a == b || a == c || b == c) return fail();
        const uint64_t token = Seed ^ (uint64_t(id)<<48) ^ round;
        *reinterpret_cast<volatile uint64_t*>(a) = token;
        *reinterpret_cast<volatile uint64_t*>(b) = ~token;
        *reinterpret_cast<volatile uint64_t*>(c) = token ^ 0x55aaULL;
        if (!M::VirtualMemory::create(cpu.space) ||
            !M::VirtualMemory::map(cpu.space, Address, a, true) ||
            !M::VirtualMemory::map(cpu.space, CrossTableAddress, b, false) ||
            !M::VirtualMemory::map(cpu.space, FarAddress, c, true)) return fail();
        const uintptr_t root = cpu.space.directory;
        if (!mapping_matches(root, Address, a, true) ||
            !mapping_matches(root, CrossTableAddress, b, false) ||
            !mapping_matches(root, FarAddress, c, true) ||
            M::VirtualMemory::map(cpu.space, Address, b, true) ||
            M::VirtualMemory::map(cpu.space, 0, a, true) ||
            M::VirtualMemory::validate_user_range(cpu.space, CrossTableAddress, 8, true) ||
            !M::VirtualMemory::validate_user_range(cpu.space, CrossTableAddress, 8, false)) return fail();
        if (!M::VirtualMemory::activate(cpu.space) ||
            M::VirtualMemory::active_directory() != root) return fail();
        // Execute real virtual accesses only on the owning hardware CPU.
        const bool good = *reinterpret_cast<volatile uint64_t*>(Address) == token &&
            *reinterpret_cast<const volatile uint64_t*>(CrossTableAddress) == ~token &&
            *reinterpret_cast<volatile uint64_t*>(FarAddress) == (token ^ 0x55aaULL) &&
            !M::VirtualMemory::destroy(cpu.space) && verify_user_copy(cpu.space, a, c, token);
        if (good) *reinterpret_cast<volatile uint64_t*>(Address) = token+1;
        M::VirtualMemory::activate_kernel();
        if (!good || M::VirtualMemory::active_directory() != directory ||
            *reinterpret_cast<volatile uint64_t*>(a) != token+1 || get_if() != initial_if) return fail();
        if (!verify_user_copy(cpu.space, a, c, token+1) || get_if() != initial_if) return fail();
        ++copy_rounds[id];
        uintptr_t released = 0;
        if (!M::VirtualMemory::unmap(cpu.space, CrossTableAddress, released) || released != b ||
            M::VirtualMemory::translate(root, CrossTableAddress).present ||
            !mapping_matches(root, Address, a, true)) return fail();
        if (!M::VirtualMemory::unmap(cpu.space, FarAddress, released) || released != c ||
            M::VirtualMemory::translate(root, FarAddress).present) return fail();
        if (!M::VirtualMemory::unmap(cpu.space, Address, released) || released != a ||
            M::VirtualMemory::translate(root, Address).present ||
            !M::VirtualMemory::destroy(cpu.space) || cpu.space.directory) return fail();
        if (!M::PhysicalMemory::release(a) || !M::PhysicalMemory::release(b) ||
            !M::PhysicalMemory::release(c) || get_if() != initial_if) return fail();
        ++cpu.rounds;
    }
    finished.fetch_or_acq_rel(bit);
    return wait_mask(finished, mask, id, gate);
}

inline bool verify(uint32_t count) noexcept {
    if (!count || count != participants || failed.load_acquire() ||
        finished.load_acquire() != ((1u << count)-1u) ||
        M::VirtualMemory::active_directory() != directory) return false;
    for (uint32_t id=0; id<count; ++id) {
        if (cpus[id].space.directory || cpus[id].rounds != Rounds || copy_rounds[id] != Rounds) return false;
    }
    if (contested_space.directory || contested_frame ||
        contested_complete.load_acquire() != 1 ||
        contested_attempted.load_acquire() != ((1u << count)-1u) ||
        contested_departed.load_acquire() != ((1u << count)-1u)) return false;
    uint32_t winners = 0;
    uint32_t rejections = 0;
    const uint32_t winner = contested_winner.load_acquire();
    if (!winner || winner > count) return false;
    for (uint32_t id=0; id<count; ++id) {
        if (contested_successes[id] != (id+1 == winner ? 1u : 0u) ||
            contested_rejections[id] != (id+1 == winner ? 0u : 4u) ||
            copy_rejections[id] != (id+1 == winner ? 0u : 2u)) return false;
        winners += contested_successes[id];
        rejections += contested_rejections[id];
    }
    return winners == 1 && rejections == 4u*(count-1u) &&
           same(baseline, M::PhysicalMemory::stats());
}

}
#endif
