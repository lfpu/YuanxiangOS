#ifndef GRAPHOS_MODULE_ABI_H
#define GRAPHOS_MODULE_ABI_H

#include <stdint.h>

// Architecture-specific trusted native module ABI.
// This ABI is separate from the Ring 3 syscall ABI.
namespace GraphOS {
namespace ModuleABI {

constexpr uint32_t Magic = 0x50415047u;
#if defined(__x86_64__)
constexpr uint32_t Version = 0x00050000u;
#else
constexpr uint32_t Version = 0x00020000u;
#endif
constexpr uint32_t CompatibilityVersion = 1u;
constexpr uint32_t MaxImageBytes = 4u * 1024u * 1024u;
constexpr uint32_t MaxStateBytes = 4096u;
constexpr uint32_t MaxStateAlignment = 16u;
constexpr uint32_t NameCapacity = 32u;
constexpr uint32_t TitleCapacity = 64u;

enum Flags : uint32_t {
    ShowInDock = 1u << 0,
    ShowInLauncher = 1u << 1,
    Resizable = 1u << 2,
    Minimizable = 1u << 3,
    Maximizable = 1u << 4
};
constexpr uint32_t ValidFlags = ShowInDock | ShowInLauncher | Resizable | Minimizable | Maximizable;

struct HostInfo {
    uint32_t magic;
    uint32_t abi_version;
    uint32_t struct_size;
    uint32_t compatibility_version;
    uint32_t application_size;
    uint32_t context_size;
    uint32_t services_size;
    uint32_t event_size;
    uint32_t draw_context_size;
    uint32_t descriptor_size;
};

// Metadata contains no embedded string pointers or C++ objects.
struct Manifest {
    uint32_t magic;
    uint32_t abi_version;
    uint32_t struct_size;
    uint32_t app_id;
    uint32_t flags;
    uint32_t icon;
    uint32_t kind;
    uint32_t default_width;
    uint32_t default_height;
    uint32_t compact_width;
    uint32_t compact_height;
    uint32_t state_size;
    uint32_t state_alignment;
    char name[NameCapacity];
    char window_title[TitleCapacity];
};

// V2 compatibility callbacks are validated by the loader against executable
// PT_LOAD ranges before conversion into kernel ApplicationDescriptor callbacks.
struct Callbacks {
    uint32_t struct_size;
    uintptr_t on_create;
    uintptr_t on_start;
    uintptr_t on_draw;
    uintptr_t on_event;
    uintptr_t on_update;
    uintptr_t on_close_request;
    uintptr_t on_destroy;
};

struct ModuleInfo {
    Manifest manifest;
    Callbacks callbacks;
};

// ELF entry point: int32_t graphos_module_query(const HostInfo*, ModuleInfo*).
// Zero indicates success. The caller owns both input and output buffers.
using QueryEntry = int32_t (*)(const HostInfo*, ModuleInfo*);

static_assert(sizeof(HostInfo) == 40, "HostInfo ABI layout");
static_assert(sizeof(Manifest) == 148, "Manifest ABI layout");
#if defined(__x86_64__)
static_assert(sizeof(Callbacks) == 64, "AMD64 callbacks ABI layout");
static_assert(sizeof(ModuleInfo) == 216, "AMD64 module ABI layout");
static_assert(__builtin_offsetof(Callbacks, on_create) == 8, "AMD64 callback alignment");
static_assert(__builtin_offsetof(ModuleInfo, callbacks) == 152, "AMD64 module callback offset");
#else
static_assert(sizeof(Callbacks) == 32, "Callbacks ABI layout");
static_assert(sizeof(ModuleInfo) == 180, "ModuleInfo ABI layout");
#endif

} // namespace ModuleABI
} // namespace GraphOS

#endif
