#include "user_manifest.h"
#include "user_elf_loader.h"
#include "elf64.h"

namespace YuanxiangOS {
namespace Loader {
namespace {

using SectionHeader = ELF64::SectionHeader;
static_assert(sizeof(SectionHeader) == 64, "ELF64 section header ABI");

bool range(uint64_t offset, uint64_t size, uint64_t limit) {
    return offset <= limit && size <= limit - offset;
}

bool equal_string(const uint8_t* data, uint64_t capacity, const char* expected) {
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
bool zero_string(const char* text, uint32_t capacity) {
    for (uint32_t i = 0; i < capacity; ++i)
        if (text[i]) return false;
    return true;
}

bool command_character(char ch) {
    return (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '-' || ch == '_';
}

bool valid_command(const char* text, uint32_t capacity) {
    if (!capacity || text[0] < 'a' || text[0] > 'z') return false;
    for (uint32_t i = 0; i < capacity; ++i) {
        if (!text[i]) return zero_string(text + i, capacity - i);
        if (!command_character(text[i])) return false;
    }
    return false;
}

bool same_command(const char* a, const char* b) {
    for (uint32_t i = 0; i < UserABI::ManifestCommandCapacity; ++i) {
        if (a[i] != b[i]) return false;
        if (!a[i]) return true;
    }
    return true;
}

}

bool UserManifest::validate(const UserABI::Manifest& m) {
    using namespace UserABI;
    if (m.magic != ManifestMagic || m.manifest_version != ManifestVersion ||
        m.struct_size != sizeof(Manifest) || m.abi_version != Version ||
        m.app_id < 4u || m.app_id > 0x7FFFFFFFu || m.reserved ||
        (m.flags & ~KnownManifestFlags) || m.max_arguments > ManifestMaxArguments ||
        m.alias_count > ManifestAliasCapacity || !valid_string(m.name, sizeof(m.name))) return false;

    bool gui = false;
    bool supervisor = false;
    uint32_t modes = 0;
    switch (m.application_type) {
        case ApplicationType::Gui: modes = GuiMode; gui = true; break;
        case ApplicationType::Cli: modes = CliMode; break;
        case ApplicationType::DualMode: modes = GuiMode | CliMode; gui = true; break;
        case ApplicationType::Service: modes = ServiceMode; supervisor = true; break;
        case ApplicationType::Internal: modes = InternalMode; supervisor = true; break;
        case ApplicationType::Diagnostic: modes = DiagnosticMode; supervisor = true; break;
        default: return false;
    }
    if (m.execution_modes != modes) return false;
    if (supervisor) {
        if (m.launch_policy != LaunchPolicy::SupervisorOnly || m.alias_count ||
            m.max_arguments || !zero_string(m.command, sizeof(m.command))) return false;
    } else {
        if (m.launch_policy != LaunchPolicy::SingleInstance &&
            m.launch_policy != LaunchPolicy::MultipleInstances) return false;
        if (!valid_command(m.command, sizeof(m.command))) return false;
    }
    if (gui) {
        if (m.launch_policy != LaunchPolicy::SingleInstance ||
            !(m.flags & (ShowInDock | ShowInLauncher)) ||
            !valid_size(m.default_width, m.default_height) ||
            !valid_size(m.compact_width, m.compact_height) ||
            m.compact_width > m.default_width || m.compact_height > m.default_height ||
            !valid_string(m.window_title, sizeof(m.window_title))) return false;
    } else if (m.flags || m.default_width || m.default_height ||
               m.compact_width || m.compact_height ||
               !zero_string(m.window_title, sizeof(m.window_title))) return false;

    for (uint32_t i = 0; i < ManifestAliasCapacity; ++i) {
        const auto& alias = m.aliases[i];
        if (i >= m.alias_count) {
            if (!zero_string(alias, sizeof(alias))) return false;
            continue;
        }
        if (!valid_command(alias, sizeof(alias)) || same_command(alias, m.command)) return false;
        for (uint32_t j = 0; j < i; ++j)
            if (same_command(alias, m.aliases[j])) return false;
    }
    return true;
}

bool UserManifest::read(const void* image, uint32_t bytes, UserABI::Manifest& manifest) {
    auto* output = reinterpret_cast<volatile uint8_t*>(&manifest);
    for (uint32_t i = 0; i < sizeof(manifest); ++i) output[i] = 0;
    UserLoadPlan plan = {};
    if (!UserElfLoader::validate(image, bytes, plan)) return false;
    const auto* data = static_cast<const uint8_t*>(image);
    const auto* header = reinterpret_cast<const ELF64::Header*>(data);
    if (!header->shnum || header->shnum > 256u ||
        header->shentsize != sizeof(SectionHeader) || !header->shstrndx ||
        header->shstrndx >= header->shnum || header->shoff < sizeof(ELF64::Header) ||
        !range(header->shoff, header->shnum * sizeof(SectionHeader), bytes)) return false;
    const auto* sections = reinterpret_cast<const SectionHeader*>(data + header->shoff);
    const auto& names = sections[header->shstrndx];
    if (names.type != 3u || !names.size || !range(names.offset, names.size, bytes)) return false;
    bool found = false;
    UserABI::Manifest candidate = {};
    for (uint32_t i = 1; i < header->shnum; ++i) {
        const auto& section = sections[i];
        if (section.name >= names.size) return false;
        // Accept both current and legacy Manifest V2 section names.
        // The existing duplicate-section rejection applies across both names.
        if (!equal_string(data + names.offset + section.name, names.size - section.name, ".yuanxiangos.manifest") &&
            !equal_string(data + names.offset + section.name, names.size - section.name, ".graphos.manifest")) continue;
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
        400, 320, 320, 260, "Counter", "Counter",
        UserABI::ApplicationType::Gui, UserABI::GuiMode,
        UserABI::LaunchPolicy::SingleInstance, 0, 0, 0, "counter", {}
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

    using namespace UserABI;
    const Manifest gui = manifest;
    manifest.manifest_version = 1;
    if (validate(manifest)) return false;
    manifest = gui;
    manifest.struct_size = 136;
    if (validate(manifest)) return false;
    manifest = gui;
    manifest.reserved = 1;
    if (validate(manifest)) return false;
    manifest = gui;
    manifest.application_type = static_cast<ApplicationType>(99);
    if (validate(manifest)) return false;
    manifest = gui;
    manifest.execution_modes |= ServiceMode;
    if (validate(manifest)) return false;
    manifest = gui;
    manifest.launch_policy = LaunchPolicy::SupervisorOnly;
    if (validate(manifest)) return false;
    manifest = gui;
    manifest.command[0] = '/';
    if (validate(manifest)) return false;
    manifest = gui;
    manifest.alias_count = 1;
    for (uint32_t i = 0; i < ManifestCommandCapacity; ++i)
        manifest.aliases[0][i] = manifest.command[i];
    if (validate(manifest)) return false;
    manifest = gui;
    manifest.alias_count = ManifestAliasCapacity + 1;
    if (validate(manifest)) return false;
    manifest = gui;
    manifest.max_arguments = ManifestMaxArguments + 1;
    if (validate(manifest)) return false;

    manifest = gui;
    manifest.application_type = ApplicationType::DualMode;
    manifest.execution_modes = GuiMode | CliMode;
    manifest.max_arguments = 8;
    if (!validate(manifest)) return false;

    Manifest cli = {};
    cli.magic = ManifestMagic;
    cli.manifest_version = ManifestVersion;
    cli.struct_size = sizeof(Manifest);
    cli.abi_version = Version;
    cli.app_id = 100;
    cli.application_type = ApplicationType::Cli;
    cli.execution_modes = CliMode;
    cli.launch_policy = LaunchPolicy::MultipleInstances;
    cli.max_arguments = ManifestMaxArguments;
    cli.name[0] = 'C';
    cli.command[0] = 'c';
    if (!validate(cli)) return false;
    manifest = cli;
    manifest.flags = ShowInLauncher;
    if (validate(manifest)) return false;
    manifest = cli;
    manifest.default_width = 400;
    if (validate(manifest)) return false;
    manifest = cli;
    manifest.application_type = ApplicationType::Service;
    manifest.execution_modes = ServiceMode;
    manifest.launch_policy = LaunchPolicy::SupervisorOnly;
    manifest.max_arguments = 0;
    if (validate(manifest)) return false;
    manifest.command[0] = 0;
    if (!validate(manifest)) return false;
    manifest.application_type = ApplicationType::Internal;
    manifest.execution_modes = InternalMode;
    if (!validate(manifest)) return false;
    manifest.application_type = ApplicationType::Diagnostic;
    manifest.execution_modes = DiagnosticMode;
    if (!validate(manifest)) return false;
    manifest.launch_policy = LaunchPolicy::MultipleInstances;
    if (validate(manifest)) return false;
    return true;
}

}
}
