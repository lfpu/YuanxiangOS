#ifndef YUANXIANGOS_PLATFORM_CPU_LOCAL_ACCESS64_H
#define YUANXIANGOS_PLATFORM_CPU_LOCAL_ACCESS64_H

#if !defined(__x86_64__)
#error CPU-local access requires AMD64
#endif

#include "cpu_local_context.h"

namespace YuanxiangOS::Platform::CpuLocal {

// Use only inside kernel execution contexts. The initial implementation
// deliberately does not change IA32_GS_BASE, IA32_KERNEL_GS_BASE or SWAPGS
// semantics. Architectural identity lookup avoids introducing an unverified
// Ring3/interrupt-entry contract into the existing kernel.
struct ApicIdentity {
    uint32_t id;
    bool valid;
};

struct CpuidRegisters {
    uint32_t eax;
    uint32_t ebx;
    uint32_t ecx;
    uint32_t edx;
};

inline CpuidRegisters cpuid(uint32_t leaf, uint32_t subleaf = 0) noexcept {
    CpuidRegisters r{};
    asm volatile("cpuid" : "=a"(r.eax), "=b"(r.ebx), "=c"(r.ecx), "=d"(r.edx)
                         : "a"(leaf), "c"(subleaf) : "memory");
    return r;
}

inline ApicIdentity current_identity() noexcept {
    const uint32_t maximum = cpuid(0).eax;
    if (maximum < 1) return {0, false};
    const auto features = cpuid(1);
    if (!(features.edx & (1u << 9))) return {0, false};
    // Prefer the full x2APIC identity when valid topology enumeration exists.
    if (maximum >= 0x1fu) {
        const auto topology = cpuid(0x1fu, 0);
        if ((topology.ebx & 0xffffu) && ((topology.ecx >> 8) & 0xffu))
            return {topology.edx, true};
    }
    if (maximum >= 0x0bu) {
        const auto topology = cpuid(0x0bu, 0);
        if ((topology.ebx & 0xffffu) && ((topology.ecx >> 8) & 0xffu))
            return {topology.edx, true};
    }
    // Legacy identity is only eight bits. Reject the fallback if x2APIC
    // mode is actually enabled instead of truncating a physical CPU ID.
    uint32_t low = 0, high = 0;
    if (!(features.edx & (1u << 5))) return {0, false};
    asm volatile("rdmsr" : "=a"(low), "=d"(high) : "c"(0x1bu));
    if (!(low & (1u << 11)) || (low & (1u << 10))) return {0, false};
    return {features.ebx >> 24, true};
}

// A bounded immutable identity scan; this never reads another CPU's
// mutable current-context fields. Duplicate matches fail closed.
inline Context* find_published(Storage& storage, uint32_t apic_id) noexcept {
    Context* match = nullptr;
    for (uint32_t id = 0; id < CpuRuntime::MaxRuntimeCpus; ++id) {
        auto* candidate = storage.slot(id);
        if (!candidate->matches(id, apic_id)) continue;
        if (match) return nullptr;
        match = candidate;
    }
    return match;
}

// Caller must prevent migration while resolving and using the pointer.
// The current non-scheduling AP fixture already satisfies that condition.
inline Context* current(Storage& storage) noexcept {
    const auto identity = current_identity();
    return identity.valid ? find_published(storage, identity.id) : nullptr;
}

}
#endif
