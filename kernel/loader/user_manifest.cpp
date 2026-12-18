#include "user_manifest.h"
#include "user_elf_loader.h"
#include "elf32.h"

namespace GraphOS {
namespace Loader {
namespace {

struct __attribute__((packed)) SectionHeader {
    uint32_t name, type, flags, address;
    uint32_t offset, size, link, info, alignment, entry_size;
};
static_assert(sizeof(SectionHeader) == 40, "ELF32 section header ABI");

bool range(uint32_t offset, uint32_t size, uint32_t limit) {
    return offset <= limit && size <= limit - offset;
}

bool equal_string(const uint8_t* data, uint32_t capacity, const char* expected) {
    uint32_t i = 0;
    while (i < capacity) {
        if (data[i] != static_cast<uint8_t>(expected[i])) return false;
        if (!data[i]) return true;
        ++i;
    }
    return false;
}

bool valid_string(const char* text, uint32_t capacity) {
    if (!capacity || !text[0]) return false;
    for (uint32_t i = 0; i < capacity; ++i) {
        const uint8_t ch = static_cast<uint8_t>(text[i]);
        if (!ch) return true;
        if (ch < 32u || ch > 126u) return false;
    }
    return false;
}

bool valid_size(uint32_t width, uint32_t height) {
    return width >= 152 && width <= 1920 && height >= 112 && height <= 1080;
}

}

bool UserManifest::validate(const UserABI::Manifest& m) {
    return m.magic == UserABI::ManifestMagic &&
           m.manifest_version == UserABI::ManifestVersion &&
           m.struct_size == sizeof(UserABI::Manifest) &&
           m.abi_version == UserABI::Version &&
           m.app_id >= 4u && m.app_id <= 0x7FFFFFFFu &&
           !(m.flags & ~UserABI::KnownManifestFlags) &&
           (m.flags & (UserABI::ShowInDock | UserABI::ShowInLauncher)) &&
           valid_size(m.default_width, m.default_height) &&
           valid_size(m.compact_width, m.compact_height) &&
           valid_string(m.name, sizeof(m.name)) &&
           valid_string(m.window_title, sizeof(m.window_title));
}

bool UserManifest::read(const void* image, uint32_t bytes, UserABI::Manifest& manifest) {
    auto* output = reinterpret_cast<volatile uint8_t*>(&manifest);
    for (uint32_t i = 0; i < sizeof(manifest); ++i) output[i] = 0;
    UserLoadPlan plan = {};
    if (!UserElfLoader::validate(image, bytes, plan)) return false;
    const auto* data = static_cast<const uint8_t*>(image);
    const auto* header = reinterpret_cast<const ELF32::Header*>(data);
    if (!header->shnum || header->shnum > 256u ||
        header->shentsize != sizeof(SectionHeader) || !header->shstrndx ||
        header->shstrndx >= header->shnum || header->shoff < sizeof(ELF32::Header) ||
        !range(header->shoff, header->shnum * sizeof(SectionHeader), bytes)) return false;
    const auto* sections = reinterpret_cast<const SectionHeader*>(data + header->shoff);
    const auto& names = sections[header->shstrndx];
    if (names.type != 3u || !names.size || !range(names.offset, names.size, bytes)) return false;
    bool found = false;
    UserABI::Manifest candidate = {};
    for (uint32_t i = 1; i < header->shnum; ++i) {
        const auto& section = sections[i];
        if (section.name >= names.size) return false;
        if (!equal_string(data + names.offset + section.name, names.size - section.name, ".graphos.manifest")) continue;
        if (found || section.type != 1u || section.size != sizeof(candidate) ||
            !range(section.offset, section.size, bytes)) return false;
        auto* target = reinterpret_cast<uint8_t*>(&candidate);
        for (uint32_t j = 0; j < sizeof(candidate); ++j) target[j] = data[section.offset + j];
        if (!validate(candidate)) return false;
        found = true;
    }
    if (!found) return false;
    manifest = candidate;
    return true;
}

bool UserManifest::self_test() {
    UserABI::Manifest manifest = {
        UserABI::ManifestMagic, UserABI::ManifestVersion, sizeof(UserABI::Manifest), UserABI::Version,
        4, UserABI::ShowInDock | UserABI::ShowInLauncher,
        400, 320, 320, 260, "Counter", "Counter"
    };
    if (!validate(manifest)) return false;
    manifest.app_id = 3;
    if (validate(manifest)) return false;
    manifest.app_id = 4;
    ++manifest.abi_version;
    if (validate(manifest)) return false;
    manifest.abi_version = UserABI::Version;
    manifest.flags |= 0x80000000u;
    if (validate(manifest)) return false;
    manifest.flags = UserABI::ShowInLauncher;
    manifest.default_width = 0xFFFFFFFFu;
    if (validate(manifest)) return false;
    manifest.default_width = 400;
    for (uint32_t i = 0; i < sizeof(manifest.name); ++i) manifest.name[i] = 'A';
    if (validate(manifest)) return false;
    manifest.name[sizeof(manifest.name) - 1] = 0;
    if (!validate(manifest)) return false;
    return true;
}

}
}
