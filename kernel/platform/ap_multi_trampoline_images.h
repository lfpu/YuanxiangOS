#ifndef YUANXIANGOS_PLATFORM_AP_MULTI_TRAMPOLINE_IMAGES_H
#define YUANXIANGOS_PLATFORM_AP_MULTI_TRAMPOLINE_IMAGES_H

#if !defined(YUANXIANGOS_AP_MULTI_FIXTURE)
#error Independent trampoline images are acceptance-only
#endif

#include "ap_startup_slots.h"
#include "ap_startup_context.h"

extern "C" const uint8_t ap_multi_trampoline_blob_start[];
extern "C" const uint8_t ap_multi_trampoline_blob_end[];

namespace YuanxiangOS::Platform::ApStartup::MultiImages {

constexpr uint32_t ImageBytes = StartupContextOffset;
constexpr uint32_t TotalBytes = SlotCount * ImageBytes;
static_assert(ImageBytes == 3584);
static_assert(TotalBytes == 25088);

inline bool valid() {
    const uintptr_t begin = reinterpret_cast<uintptr_t>(ap_multi_trampoline_blob_start);
    const uintptr_t end = reinterpret_cast<uintptr_t>(ap_multi_trampoline_blob_end);
    if (end <= begin || end - begin != TotalBytes) return false;
    // Every embedded variant must differ from every other variant.
    for (uint32_t i = 0; i < SlotCount; ++i) {
        for (uint32_t j = i + 1; j < SlotCount; ++j) {
            bool different = false;
            for (uint32_t offset = 0; offset < ImageBytes; ++offset) {
                if (ap_multi_trampoline_blob_start[i * ImageBytes + offset] !=
                    ap_multi_trampoline_blob_start[j * ImageBytes + offset]) {
                    different = true;
                    break;
                }
            }
            if (!different) return false;
        }
    }
    return true;
}

inline const uint8_t* image(uint32_t logical_id, uint32_t address) {
    if (!logical_id || logical_id > SlotCount ||
        address != SlotBase + (logical_id - 1) * SlotBytes) return nullptr;
    const uintptr_t begin = reinterpret_cast<uintptr_t>(ap_multi_trampoline_blob_start);
    const uintptr_t end = reinterpret_cast<uintptr_t>(ap_multi_trampoline_blob_end);
    if (end <= begin || end - begin != TotalBytes) return nullptr;
    return ap_multi_trampoline_blob_start + (logical_id - 1) * ImageBytes;
}

}
#endif
