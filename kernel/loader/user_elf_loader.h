#ifndef GRAPHOS_USER_ELF_LOADER_H
#define GRAPHOS_USER_ELF_LOADER_H

#include <stdint.h>
#include "elf32.h"

namespace GraphOS {
namespace Loader {

constexpr uint32_t MaxUserSegments = 16;
constexpr uint32_t MaxUserImagePages = 252;

struct UserLoadSegment {
    uint32_t address;
    uint32_t file_offset;
    uint32_t file_bytes;
    uint32_t memory_bytes;
    uint32_t first_page;
    uint32_t page_count;
    uint32_t flags;
};

struct UserLoadPlan {
    uint32_t entry;
    uint32_t segment_count;
    uint32_t total_pages;
    UserLoadSegment segments[MaxUserSegments];
};

// Restricted ELF32 ET_EXEC validation for CPL3 applications.
// This loader does not allocate memory or invoke executable code.
class UserElfLoader {
public:
    static bool validate(const void* image, uint32_t bytes, UserLoadPlan& plan);
    static bool self_test();
};

}
}

#endif
