#ifndef GRAPHOS_USER_MANIFEST_H
#define GRAPHOS_USER_MANIFEST_H

#include <stdint.h>
#include "syscall.h"

namespace GraphOS {
namespace UserABI {

constexpr uint32_t ManifestMagic = 0x50504147u; // GAPP, little-endian
constexpr uint32_t ManifestVersion = 1;
constexpr uint32_t ManifestNameCapacity = 32;
constexpr uint32_t ManifestTitleCapacity = 64;

enum ManifestFlags : uint32_t {
    ShowInDock = 1u << 0,
    ShowInLauncher = 1u << 1,
    Minimizable = 1u << 2,
    Maximizable = 1u << 3,
    Resizable = 1u << 4
};

constexpr uint32_t KnownManifestFlags = ShowInDock | ShowInLauncher |
                                        Minimizable | Maximizable | Resizable;

// Pointer-free metadata stored in the ELF .graphos.manifest section.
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
};

static_assert(sizeof(Manifest) == 136, "GraphOS user manifest ABI mismatch");

}
}

#define GRAPHOS_USER_MANIFEST __attribute__((used, section(".graphos.manifest"), aligned(4)))

#endif
