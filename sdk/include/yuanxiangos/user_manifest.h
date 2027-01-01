#ifndef YUANXIANGOS_USER_MANIFEST_H
#define YUANXIANGOS_USER_MANIFEST_H

#include <stdint.h>
#include "syscall.h"

namespace YuanxiangOS {
namespace UserABI {

constexpr uint32_t ManifestMagic = 0x50504147u; // GAPP, little-endian
constexpr uint32_t ManifestVersion = 2;
constexpr uint32_t ManifestNameCapacity = 32;
constexpr uint32_t ManifestTitleCapacity = 64;

constexpr uint32_t ManifestCommandCapacity = 32;
constexpr uint32_t ManifestAliasCapacity = 4;
constexpr uint32_t ManifestMaxArguments = 32;

enum class ApplicationType : uint32_t {
    Gui = 1, Cli = 2, Service = 3, DualMode = 4,
    Internal = 5, Diagnostic = 6
};

enum ExecutionMode : uint32_t {
    GuiMode = 1u << 0,
    CliMode = 1u << 1,
    ServiceMode = 1u << 2,
    InternalMode = 1u << 3,
    DiagnosticMode = 1u << 4
};

enum class LaunchPolicy : uint32_t {
    SingleInstance = 1,
    MultipleInstances = 2,
    SupervisorOnly = 3
};
enum ManifestFlags : uint32_t {
    ShowInDock = 1u << 0,
    ShowInLauncher = 1u << 1,
    Minimizable = 1u << 2,
    Maximizable = 1u << 3,
    Resizable = 1u << 4
};

constexpr uint32_t KnownManifestFlags = ShowInDock | ShowInLauncher |
                                        Minimizable | Maximizable | Resizable;

// Pointer-free metadata stored in the ELF .yuanxiangos.manifest section.
// The kernel reads this structure as data; no user code runs at registration.
struct Manifest {
    uint32_t magic;
    uint32_t manifest_version;
    uint32_t struct_size;
    uint32_t abi_version;
    uint32_t app_id;
    uint32_t flags;
    uint32_t default_width;
    uint32_t default_height;
    uint32_t compact_width;
    uint32_t compact_height;
    char name[ManifestNameCapacity];
    char window_title[ManifestTitleCapacity];
    ApplicationType application_type;
    uint32_t execution_modes;
    LaunchPolicy launch_policy;
    uint32_t max_arguments;
    uint32_t alias_count;
    uint32_t reserved;
    char command[ManifestCommandCapacity];
    char aliases[ManifestAliasCapacity][ManifestCommandCapacity];
};

static_assert(sizeof(Manifest) == 320, "YuanxiangOS Manifest V2 ABI mismatch");
static_assert(__builtin_offsetof(Manifest, application_type) == 136, "Manifest V2 type offset");
static_assert(__builtin_offsetof(Manifest, command) == 160, "Manifest V2 command offset");
static_assert(__builtin_offsetof(Manifest, aliases) == 192, "Manifest V2 aliases offset");

}
}

#define YUANXIANGOS_USER_MANIFEST __attribute__((used, section(".yuanxiangos.manifest"), aligned(4)))


// Metadata for supervisor-owned executables. This declaration does not grant
// launch authority, capabilities, listener ownership or automatic startup.
#define YUANXIANGOS_SUPERVISED_MANIFEST(ID, NAME, TYPE, MODE) \
    YUANXIANGOS_USER_MANIFEST static const ::YuanxiangOS::UserABI::Manifest yuanxiangos_supervised_manifest = { \
        ::YuanxiangOS::UserABI::ManifestMagic, ::YuanxiangOS::UserABI::ManifestVersion, \
        sizeof(::YuanxiangOS::UserABI::Manifest), ::YuanxiangOS::UserABI::Version, \
        ID, 0, 0, 0, 0, 0, NAME, "", \
        ::YuanxiangOS::UserABI::ApplicationType::TYPE, ::YuanxiangOS::UserABI::MODE, \
        ::YuanxiangOS::UserABI::LaunchPolicy::SupervisorOnly, 0, 0, 0, "", {} \
    }
#endif
