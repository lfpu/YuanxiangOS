#ifndef YUANXIANGOS_PLATFORM_AP_STARTUP_CONTEXT_H
#define YUANXIANGOS_PLATFORM_AP_STARTUP_CONTEXT_H

#include <stdint.h>
#include <stddef.h>

namespace YuanxiangOS::Platform::ApStartup {

constexpr uint32_t StartupPageAddress = 0x70000;
constexpr uint32_t StartupPageSize = 4096;
constexpr uint32_t StartupContextOffset = 0xE00;
constexpr uint32_t StartupContextMagic = 0x47524150u;
constexpr uint32_t StartupContextVersion = 1;

// Assembly ABI shared with the isolated AP trampoline. Immutable after
// publication except for the explicitly atomic handshake fields.
// A single launch context is sufficient for the initial one-AP experiment.
struct alignas(16) StartupContext {
    uint32_t magic;
    uint32_t version;
    uint32_t cr3;
    uint32_t logical_id;
    uint32_t apic_id;
    uint32_t enable_nx;
    uint64_t stack_top;
    uint64_t entry;
    uint64_t resource;
    uint32_t stage;
    uint32_t observed_apic_id;
    uint64_t reserved;
};

static_assert(sizeof(StartupContext) == 64);
static_assert(alignof(StartupContext) == 16);
static_assert(offsetof(StartupContext, magic) == 0);
static_assert(offsetof(StartupContext, version) == 4);
static_assert(offsetof(StartupContext, cr3) == 8);
static_assert(offsetof(StartupContext, logical_id) == 12);
static_assert(offsetof(StartupContext, apic_id) == 16);
static_assert(offsetof(StartupContext, enable_nx) == 20);
static_assert(offsetof(StartupContext, stack_top) == 24);
static_assert(offsetof(StartupContext, entry) == 32);
static_assert(offsetof(StartupContext, resource) == 40);
static_assert(offsetof(StartupContext, stage) == 48);
static_assert(offsetof(StartupContext, observed_apic_id) == 52);
static_assert(StartupContextOffset + sizeof(StartupContext) <= StartupPageSize);

enum class StartupStage : uint32_t {
    Empty = 0,
    Armed = 1,
    EnteredLongMode = 2,
    PrivateDescriptorsActive = 3,
    Parked = 4,
    Failed = 0xFFFFFFFFu
};

inline bool valid_kernel_address(uint64_t address) {
    return address >= 0x100000ULL && address < 0x100000000ULL;
}

inline bool valid_context(const StartupContext& context, uint32_t bsp_apic_id) {
    return context.magic == StartupContextMagic &&
        context.version == StartupContextVersion &&
        context.cr3 >= 0x100000u && !(context.cr3 & 0xFFFu) &&
        context.logical_id > 0 && context.logical_id < 8 &&
        context.apic_id < 255 && context.apic_id != bsp_apic_id &&
        context.enable_nx <= 1 &&
        valid_kernel_address(context.stack_top) && !(context.stack_top & 15u) &&
        valid_kernel_address(context.entry) &&
        valid_kernel_address(context.resource) && !(context.resource & 7u) &&
        context.stage == static_cast<uint32_t>(StartupStage::Armed) &&
        context.observed_apic_id == UINT32_MAX && context.reserved == 0;
}

inline uint32_t load_stage(const StartupContext& context) {
    return __atomic_load_n(&context.stage, __ATOMIC_ACQUIRE);
}

inline void publish_stage(StartupContext& context, StartupStage stage) {
    __atomic_store_n(&context.stage, static_cast<uint32_t>(stage), __ATOMIC_RELEASE);
}

}
#endif
