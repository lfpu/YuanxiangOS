#include "application_registry.h"
#include "user_elf_loader.h"

namespace YuanxiangOS::Loader {
namespace {

ApplicationRegistry registry;

bool equal_command(const char* a, const char* b) {
    if (!a || !b || !a[0] || !b[0]) return false;
    for (uint32_t i = 0; i < UserABI::ManifestCommandCapacity; ++i) {
        if (a[i] != b[i]) return false;
        if (!a[i]) return true;
    }
    return false;
}

bool matches_command(const UserABI::Manifest& manifest, const char* command) {
    // GUI commands also occupy the shared command namespace: Terminal
    // must be able to resolve GUI applications without ambiguous aliases.
    if (!(manifest.execution_modes & (UserABI::GuiMode | UserABI::CliMode))) return false;
    if (equal_command(manifest.command, command)) return true;
    for (uint32_t i = 0; i < manifest.alias_count; ++i)
        if (equal_command(manifest.aliases[i], command)) return true;
    return false;
}

}

ApplicationRegistry& application_registry() { return registry; }

Result ApplicationRegistry::register_executable(const FS::Entry& executable, AppId* registered_id) {
    if (registered_id) *registered_id = 0;
    if (executable.is_directory || !executable.data || !executable.size)
        return Result::InvalidArgument;
    UserABI::Manifest manifest{};
    // UserManifest::read already performs complete ELF structural validation.
    if (!UserManifest::read(executable.data, executable.size, manifest))
        return Result::InvalidArgument;
    // IDs 1..3 are reserved for trusted native desktop applications.
    if (manifest.app_id <= AboutAppId) return Result::PermissionDenied;
    if (find(manifest.app_id) || find_executable(&executable)) return Result::Duplicate;

    Entry candidate{};
    candidate.executable = &executable;
    candidate.image = executable.data;
    candidate.bytes = executable.size;
    candidate.manifest = manifest;
    if (!Security::Sha256::digest(candidate.image, candidate.bytes, candidate.digest))
        return Result::Failed;

    for (uint32_t i = 0; i < count_; ++i) {
        const auto& existing = entries_[i];
        if (existing.image == candidate.image ||
            (existing.bytes == candidate.bytes && Security::Sha256::equal(existing.digest, candidate.digest)))
            return Result::Duplicate;
        if (matches_command(existing.manifest, manifest.command)) return Result::Duplicate;
        for (uint32_t alias = 0; alias < manifest.alias_count; ++alias)
            if (matches_command(existing.manifest, manifest.aliases[alias])) return Result::Duplicate;
    }
    if (count_ == Capacity) return Result::CapacityExceeded;
    entries_[count_++] = candidate;
    if (registered_id) *registered_id = manifest.app_id;
    return Result::Ok;
}

const ApplicationRegistry::Entry* ApplicationRegistry::find(AppId id) const {
    if (!id) return nullptr;
    for (uint32_t i = 0; i < count_; ++i)
        if (entries_[i].manifest.app_id == id) return &entries_[i];
    return nullptr;
}

const ApplicationRegistry::Entry* ApplicationRegistry::find_executable(const FS::Entry* executable) const {
    if (!executable) return nullptr;
    for (uint32_t i = 0; i < count_; ++i)
        if (entries_[i].executable == executable) return &entries_[i];
    return nullptr;
}

const ApplicationRegistry::Entry* ApplicationRegistry::find_command(const char* command) const {
    for (uint32_t i = 0; i < count_; ++i)
        if (matches_command(entries_[i].manifest, command)) return &entries_[i];
    return nullptr;
}

const ApplicationRegistry::Entry* ApplicationRegistry::at(uint32_t index) const {
    return index < count_ ? &entries_[index] : nullptr;
}

bool ApplicationRegistry::verify_identity(const Entry& entry) const {
    if (find(entry.manifest.app_id) != &entry || !entry.executable ||
        entry.executable->is_directory || entry.executable->data != entry.image ||
        entry.executable->size != entry.bytes) return false;
    uint8_t actual[Security::Sha256::DigestBytes]{};
    return Security::Sha256::digest(entry.image, entry.bytes, actual) &&
           Security::Sha256::equal(entry.digest, actual);
}

}
