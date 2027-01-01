#ifndef YUANXIANGOS_PLATFORM_SMP_FPU_FIXTURE_H
#define YUANXIANGOS_PLATFORM_SMP_FPU_FIXTURE_H

#if !defined(YUANXIANGOS_SMP_FIXTURE)
#error FPU acceptance is fixture-only
#endif

#include "../arch/x86/fpu_context64.h"
#include "../arch/x86/interrupt_state.h"
#include "cpu_local_access64.h"
#include "cpu_runtime_table.h"
#include "smp_scheduler_stack_fixture.h"
#include "../sync/atomic.h"

namespace YuanxiangOS::Platform::SmpFixture::FpuAcceptance {
namespace F = X86::FpuContext64;
namespace A = StackAcceptance;
constexpr uint32_t Rounds = 1000;

struct alignas(64) Cpu {
    F::Image original;
    F::Image first;
    F::Image second;
    F::Image fresh;
    F::Image observed;
    uint32_t apic_id = 0;
    uint32_t mask = 0;
    uint32_t completed = 0;
    bool restored = false;
};
inline Cpu cpus[CpuRuntime::MaxRuntimeCpus];
inline uint32_t participants = 0;
inline uintptr_t directory = 0;

inline uint64_t read_cr0() noexcept {
    uint64_t value;
    asm volatile("mov %%cr0, %0" : "=r"(value));
    return value;
}
inline uint64_t read_cr4() noexcept {
    uint64_t value;
    asm volatile("mov %%cr4, %0" : "=r"(value));
    return value;
}
inline void write_cr0(uint64_t value) noexcept {
    asm volatile("mov %0, %%cr0" :: "r"(value) : "memory");
}
inline void write_cr4(uint64_t value) noexcept {
    asm volatile("mov %0, %%cr4" :: "r"(value) : "memory");
}
inline bool prepare(const CpuRuntime::Table& table, uintptr_t root) noexcept {
    if (participants || !table.count() || table.count() > CpuRuntime::MaxRuntimeCpus ||
        A::read_cr3() != root) return false;
    for (uint32_t id = 0; id < table.count(); ++id) {
        const auto* item = table.get(id);
        if (!item || item->logical_id != id) return false;
        cpus[id].apic_id = item->apic_id;
    }
    const uintptr_t begin = reinterpret_cast<uintptr_t>(cpus) & ~uintptr_t(4095);
    const uintptr_t end = reinterpret_cast<uintptr_t>(cpus) + sizeof(cpus);
    for (uintptr_t page = begin; page < end; page += 4096) {
        const auto mapping = Memory::VirtualMemory::translate(root, page);
        if (!mapping.present || !mapping.writable || mapping.user || mapping.physical != page) return false;
    }
    directory = root;
    participants = table.count();
    return true;
}

inline bool compare(const F::Image& actual, const F::Image& expected) noexcept {
    if (actual.bytes[0] != expected.bytes[0] || actual.bytes[1] != expected.bytes[1] ||
        actual.bytes[4] != expected.bytes[4] || F::read32(actual, 24) != F::read32(expected, 24)) return false;
    // Compare all 80-bit x87/MMX slots, excluding their reserved padding.
    for (uint32_t slot = 0; slot < 8; ++slot)
        for (uint32_t byte = 0; byte < 10; ++byte)
            if (actual.bytes[32 + slot * 16 + byte] != expected.bytes[32 + slot * 16 + byte]) return false;
    if (actual.bytes[2] != expected.bytes[2] || actual.bytes[3] != expected.bytes[3]) return false;
    for (uint32_t i = 160; i < 416; ++i)
        if (actual.bytes[i] != expected.bytes[i]) return false;
    return true;
}

inline void pattern(F::Image& image, uint32_t cpu, uint32_t seed) noexcept {
    // Construct eight distinct valid normalized 80-bit x87 values.
    image.bytes[4] = 0xff;
    for (uint32_t slot = 0; slot < 8; ++slot) {
        const uint32_t offset = 32 + slot * 16;
        for (uint32_t byte = 0; byte < 8; ++byte)
            image.bytes[offset + byte] = static_cast<uint8_t>(slot * 23u + byte * 37u + cpu * 19u + seed);
        image.bytes[offset + 7] |= 0x80;
        image.bytes[offset + 8] = static_cast<uint8_t>(slot + 1);
        image.bytes[offset + 9] = 0x40;
    }
    for (uint32_t i = 160; i < 416; ++i)
        image.bytes[i] = static_cast<uint8_t>(i * 37u + cpu * 19u + seed);
}

// Only the owning CPU may access its hardware state. No interrupts,
// allocator calls, user execution or cross-CPU waiting while enabled.
inline bool execute(uint32_t id) noexcept {
    if (id >= participants || A::read_cr3() != directory) return false;
    auto& cpu = cpus[id];
    const auto identity = CpuLocal::current_identity();
    if (!identity.valid || identity.id != cpu.apic_id) return false;
    const uint32_t maximum = CpuLocal::cpuid(0).eax;
    if (maximum < 1 || !F::supported(maximum, CpuLocal::cpuid(1).edx)) return false;
    const auto flags = X86::save_and_disable_interrupts();
    const uint64_t original_cr0 = read_cr0();
    const uint64_t original_cr4 = read_cr4();
    if (!F::supported_control_state(original_cr4)) {
        X86::restore_interrupts(flags);
        return false;
    }
    const uint64_t enabled0 = F::enabled_cr0(original_cr0);
    const uint64_t enabled4 = F::enabled_cr4(original_cr4);
    write_cr0(enabled0);
    write_cr4(enabled4);
    bool ok = read_cr0() == enabled0 && read_cr4() == enabled4;
    if (ok) {
        F::save(cpu.original);
        cpu.mask = F::effective_mask(F::read32(cpu.original, 28));
        ok = F::valid_image(cpu.original, cpu.mask) && F::initialize(cpu.first, cpu.mask) &&
             F::initialize(cpu.second, cpu.mask) && F::initialize(cpu.fresh, cpu.mask);
        if (ok) {
            pattern(cpu.first, id, 17);
            pattern(cpu.second, id, 113);
            cpu.first.bytes[1] = 0x07;
            cpu.second.bytes[1] = 0x0b;
            F::write32(cpu.first, 24, F::DefaultMxcsr | 0x2000);
            F::write32(cpu.second, 24, F::DefaultMxcsr | 0x4000);
            for (uint32_t round = 0; ok && round < Rounds; ++round) {
                ok = F::restore(cpu.first, cpu.mask);
                if (ok) { F::save(cpu.observed); ok = compare(cpu.observed, cpu.first); }
                if (ok) ok = F::restore(cpu.second, cpu.mask);
                if (ok) { F::save(cpu.observed); ok = compare(cpu.observed, cpu.second); }
                if (ok) ok = F::restore(cpu.fresh, cpu.mask);
                if (ok) { F::save(cpu.observed); ok = compare(cpu.observed, cpu.fresh); }
                if (ok) ++cpu.completed;
            }
            // Always restore the original hardware state after test use.
            const bool restored = F::restore(cpu.original, cpu.mask);
            if (restored) {
                F::save(cpu.observed);
                cpu.restored = compare(cpu.observed, cpu.original);
            }
            ok = ok && restored && cpu.restored;
        }
    }
    write_cr4(original_cr4);
    write_cr0(original_cr0);
    ok = ok && read_cr4() == original_cr4 && read_cr0() == original_cr0 &&
         A::read_cr3() == directory && A::interrupts_disabled();
    X86::restore_interrupts(flags);
    return ok;
}

inline bool verify(uint32_t count) noexcept {
    if (!count || participants != count) return false;
    for (uint32_t id = 0; id < count; ++id) {
        const auto& cpu = cpus[id];
        if (!F::valid_mask(cpu.mask) || cpu.completed != Rounds || !cpu.restored) return false;
    }
    return true;
}

}
#endif
