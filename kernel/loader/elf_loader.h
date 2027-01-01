#ifndef YUANXIANGOS_ELF_LOADER_H
#define YUANXIANGOS_ELF_LOADER_H

#include <stdint.h>
#include "../apps/application.h"

namespace YuanxiangOS {
namespace Loader {

constexpr uint32_t MaxLoadSegments = 16;
constexpr uint32_t MaxProgramHeaders = 32;
constexpr uint32_t MaxImageBytes = 4u * 1024u * 1024u;

struct LoadedSegment {
    uint32_t virtual_address;
    uint32_t memory_size;
    uint32_t flags;
};

// Ownership is exclusive. Do not copy a live LoadedImage or release an
// image while application descriptors or callbacks still reference it.
struct LoadedImage {
    uintptr_t allocation;
    uint32_t page_count;
    uint32_t virtual_base;
    uint32_t image_size;
    uintptr_t entry;
    uint32_t segment_count;
    LoadedSegment segments[MaxLoadSegments];
};

class ElfLoader {
public:
    // Structural validation without allocation or execution.
    static Result validate(const void* data, uint32_t size);

    // The output must be zero-initialized and must not own a live image.
    // Load validated PT_LOAD segments and apply supported relocations.
    // This function never invokes application code.
    static Result load(const void* data, uint32_t size, LoadedImage* out);

    // Validate a runtime address against the image's loaded segments.
    static bool contains(const LoadedImage& image, uintptr_t address,
                         uint32_t size, uint32_t required_flags);

    // Release all image pages and reset its metadata on success.
    static bool unload(LoadedImage* image);
};

} // namespace Loader
} // namespace YuanxiangOS

#endif
