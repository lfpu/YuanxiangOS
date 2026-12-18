#include "boot_modules.h"
#include "../multiboot.h"
#include "../memory/memory_init.h"
#include "elf_loader.h"

namespace GraphOS {
namespace Loader {
namespace {

BootApplication applications[MaxBootApplications];
uint32_t application_count = 0;
bool initialized = false;

char lower(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
}

bool equal_name(const char* a, const char* b) {
    while (*a && *b) {
        if (lower(*a++) != lower(*b++)) return false;
    }
    return *a == *b;
}

bool parse_name(uint32_t address, char* name) {
    if (!address || address > 0xFFFFFFFFu - BootApplicationNameCapacity) return false;
    const char* source = reinterpret_cast<const char*>(address);
    uint32_t length = 0;
    while (length < BootApplicationNameCapacity - 1u) {
        const char c = source[length];
        if (!c) break;
        const bool allowed = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                             (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
        if (!allowed) return false;
        name[length++] = c;
    }
    if (source[length] != 0 || length <= 5 || name[0] == '.') return false;
    name[length] = 0;
    const char* extension = name + length - 5;
    return equal_name(extension, ".gapp");
}

} // namespace

bool BootModules::init() {
    if (initialized) return true;
    if (!Memory::ready()) return false;
    application_count = 0;
    const auto* info = reinterpret_cast<const MultibootInfo*>(multiboot_info_ptr);
    if (multiboot_boot_magic != MultibootBootMagic || !info) return false;
    if (!(info->flags & MultibootModulesFlag) || !info->mods_count) {
        initialized = true;
        return true;
    }
    if (!info->mods_addr || info->mods_count > 4096u ||
        static_cast<uint64_t>(info->mods_addr) +
        static_cast<uint64_t>(info->mods_count) * sizeof(MultibootModule) > 0x100000000ULL)
        return false;

    const auto* modules = reinterpret_cast<const MultibootModule*>(info->mods_addr);
    for (uint32_t i = 0; i < info->mods_count; ++i) {
        const auto& module = modules[i];
        BootApplication candidate = {};
        if (!parse_name(module.string, candidate.name)) continue;
        if (!module.start || module.end <= module.start) continue;
        candidate.size = module.end - module.start;
        if (candidate.size > MaxImageBytes) continue;
        candidate.data = reinterpret_cast<const uint8_t*>(module.start);
        bool duplicate = false;
        for (uint32_t j = 0; j < application_count; ++j) {
            if (equal_name(applications[j].name, candidate.name)) duplicate = true;
        }
        if (duplicate || application_count >= MaxBootApplications) continue;
        applications[application_count++] = candidate;
    }
    initialized = true;
    return true;
}

uint32_t BootModules::count() { return application_count; }

const BootApplication* BootModules::at(uint32_t index) {
    return index < application_count ? &applications[index] : nullptr;
}

} // namespace Loader
} // namespace GraphOS
