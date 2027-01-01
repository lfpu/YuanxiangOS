#ifndef YUANXIANGOS_X86_PROCESS_FPU64_H
#define YUANXIANGOS_X86_PROCESS_FPU64_H

#include "fpu_context64.h"

namespace YuanxiangOS::X86::ProcessFpu64 {
namespace F = FpuContext64;
constexpr uint32_t TrustedMask = F::FallbackMxcsrMask;

// One persistent image per process, initialized before scheduler publication.
struct alignas(16) Context {
    F::Image image;
    bool initialized = false;
    bool authorized = false;

    // Trusted launch policy only, before the first dispatch.
    bool authorize(uint32_t dispatches) noexcept {
        if (!initialized || authorized || dispatches) return false;
        authorized=true;
        return true;
    }

    bool initialize() noexcept {
        if (initialized || !F::initialize(image, TrustedMask)) return false;
        initialized = true;
        return true;
    }
    bool compatible(uint32_t mask) const noexcept {
        return initialized && (mask & TrustedMask) == TrustedMask &&
               F::valid_image(image, TrustedMask) && F::valid_image(image, mask);
    }
};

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
inline bool interrupts_disabled() noexcept {
    uint64_t flags;
    asm volatile("pushfq; popq %0" : "=r"(flags) :: "memory");
    return !(flags & 0x200u);
}
inline bool hardware_supported() noexcept {
    uint32_t a=0,b,c=0,d;
    asm volatile("cpuid" : "+a"(a), "=b"(b), "+c"(c), "=d"(d));
    const uint32_t maximum=a;
    if (maximum<1) return false;
    a=1; c=0;
    asm volatile("cpuid" : "+a"(a), "=b"(b), "+c"(c), "=d"(d));
    return F::supported(maximum,d);
}

// CPU-local transaction. The caller owns the dispatch ticket, process
// image and executing CPU for the entire interval. No scheduling handoff
// is permitted until leave() has successfully restored the original state.
class alignas(16) CpuSession {
    F::Image original_{};
    F::Image observed_{};
    uint64_t cr0_=0;
    uint64_t cr4_=0;
    uint32_t mask_=0;
    Context* active_=nullptr;
public:
    CpuSession() = default;
    CpuSession(const CpuSession&) = delete;
    CpuSession& operator=(const CpuSession&) = delete;
    bool active() const noexcept { return active_ != nullptr; }

    bool enter(Context& task) noexcept {
        if (active_ || !task.authorized || !interrupts_disabled() || !task.compatible(TrustedMask) ||
            !hardware_supported()) return false;
        cr0_=read_cr0(); cr4_=read_cr4();
        if (!F::supported_control_state(cr4_)) return false;
        write_cr0(F::enabled_cr0(cr0_));
        write_cr4(F::enabled_cr4(cr4_));
        if (read_cr0()!=F::enabled_cr0(cr0_) || read_cr4()!=F::enabled_cr4(cr4_)) {
            write_cr4(cr4_); write_cr0(cr0_);
            return false;
        }
        F::save(original_);
        mask_=F::effective_mask(F::read32(original_,28));
        if (!F::valid_image(original_,mask_) || !task.compatible(mask_)) {
            write_cr4(cr4_); write_cr0(cr0_);
            return false;
        }
        if (!F::restore(task.image,mask_)) {
            write_cr4(cr4_); write_cr0(cr0_);
            return false;
        }
        active_=&task;
        return true;
    }

    // Compare architecturally meaningful Legacy state, not reserved padding.
    static bool equal_state(const F::Image& a, const F::Image& b) noexcept {
        for (unsigned i=0;i<4;++i) if (a.bytes[i]!=b.bytes[i]) return false;
        if (a.bytes[4]!=b.bytes[4] || F::read32(a,24)!=F::read32(b,24)) return false;
        for (unsigned slot=0;slot<8;++slot)
            for (unsigned byte=0;byte<10;++byte)
                if (a.bytes[32+slot*16+byte]!=b.bytes[32+slot*16+byte]) return false;
        for (unsigned i=160;i<416;++i) if (a.bytes[i]!=b.bytes[i]) return false;
        return true;
    }

    bool leave(Context& task) noexcept {
        if (active_!=&task || !interrupts_disabled() ||
            read_cr0()!=F::enabled_cr0(cr0_) || read_cr4()!=F::enabled_cr4(cr4_)) return false;
        F::save(task.image);
        const bool valid=task.compatible(mask_);
        if (!F::restore(original_,mask_)) return false;
        F::save(observed_);
        const bool restored=equal_state(original_,observed_);
        write_cr4(cr4_); write_cr0(cr0_);
        if (!valid || !restored || read_cr0()!=cr0_ || read_cr4()!=cr4_) return false;
        active_=nullptr;
        return true;
    }
};
}
#endif
