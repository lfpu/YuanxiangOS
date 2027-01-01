#include "module_manager.h"
#include "elf64.h"
#include "../apps/application_manager.h"
#include "../apps/app_services.h"
#include "../memory/memory_init.h"
#include "../../sdk/include/yuanxiangos/compatibility_v1.h"

namespace YuanxiangOS {
namespace Loader {
namespace {

namespace ABI = ModuleABI;
using AM = ApplicationManager;

struct ModuleRecord {
    bool used;
    AppId id;
    LoadedImage image;
    uint32_t abi_version;
    char name[ABI::NameCapacity];
    char title[ABI::TitleCapacity];
};

ModuleRecord modules[ModuleManager::Capacity];
bool operation_active = false;

struct OperationGuard {
    OperationGuard() { operation_active = true; }
    ~OperationGuard() { operation_active = false; }
};

ModuleRecord* find_module(AppId id) {
    if (!id) return nullptr;
    for (uint32_t i = 0; i < ModuleManager::Capacity; ++i) {
        if (modules[i].used && modules[i].id == id) return &modules[i];
    }
    return nullptr;
}

ModuleRecord* free_record() {
    for (uint32_t i = 0; i < ModuleManager::Capacity; ++i) {
        if (!modules[i].used && !modules[i].image.allocation) return &modules[i];
    }
    return nullptr;
}

bool valid_string(const char* text, uint32_t capacity) {
    if (!text || !capacity || !text[0]) return false;
    for (uint32_t i = 0; i < capacity; ++i) {
        const uint8_t c = static_cast<uint8_t>(text[i]);
        if (!c) return true;
        if (c < 32 || c > 126) return false;
    }
    return false;
}

bool valid_dimension(uint32_t value) {
    return value > 0 && value <= 8192u;
}

Result validate_manifest(const ABI::Manifest& m) {
    if (m.magic != ABI::Magic || m.abi_version != ABI::Version ||
        m.struct_size != sizeof(ABI::Manifest)) return Result::Unsupported;
    if (!m.app_id || m.app_id <= AboutAppId || (m.flags & ~ABI::ValidFlags))
        return Result::InvalidArgument;
    if (!valid_string(m.name, ABI::NameCapacity) ||
        !valid_string(m.window_title, ABI::TitleCapacity)) return Result::InvalidArgument;
    if (!valid_dimension(m.default_width) || !valid_dimension(m.default_height) ||
        !valid_dimension(m.compact_width) || !valid_dimension(m.compact_height))
        return Result::InvalidArgument;
    if (m.state_size > AM::StateCapacity || !m.state_alignment ||
        m.state_alignment > AM::StateAlignment ||
        (m.state_alignment & (m.state_alignment - 1u))) return Result::InvalidArgument;
    if (m.icon > static_cast<uint32_t>(IconId::Generic) ||
        m.kind > static_cast<uint32_t>(AppKind::ModalDialog)) return Result::Unsupported;
    if (m.kind == static_cast<uint32_t>(AppKind::ModalDialog) &&
        (m.flags & (ABI::Resizable | ABI::Minimizable | ABI::Maximizable)))
        return Result::InvalidArgument;
    if (AM::find_descriptor(m.app_id)) return Result::Duplicate;
    return Result::Ok;
}

bool valid_callback(const LoadedImage& image, uintptr_t address, bool required) {
    if (!address) return !required;
    return ElfLoader::contains(image, address, 1, ELF64::FlagExecute);
}

bool valid_callbacks(const LoadedImage& image, const ABI::Callbacks& cb) {
    return cb.struct_size == sizeof(ABI::Callbacks) &&
           valid_callback(image, cb.on_create, true) &&
           valid_callback(image, cb.on_start, true) &&
           valid_callback(image, cb.on_draw, true) &&
           valid_callback(image, cb.on_event, true) &&
           valid_callback(image, cb.on_update, false) &&
           valid_callback(image, cb.on_close_request, false) &&
           valid_callback(image, cb.on_destroy, true);
}

void copy_string(char* dest, const char* source, uint32_t capacity) {
    uint32_t i = 0;
    while (i + 1 < capacity && source[i]) {
        dest[i] = source[i];
        ++i;
    }
    while (i < capacity) dest[i++] = 0;
}

} // namespace

Result ModuleManager::load_and_register(const void* data, uint32_t size, AppId* out_id) {
    if (!out_id) return Result::InvalidArgument;
    *out_id = 0;
    if (operation_active) return Result::Busy;
    if (!Memory::ready()) return Result::Unsupported;
    if (AM::registered_count() >= AM::RegistryCapacity) return Result::CapacityExceeded;
    ModuleRecord* record = free_record();
    if (!record) return Result::CapacityExceeded;
    OperationGuard guard;

    LoadedImage image = {};
    Result result = ElfLoader::load(data, size, &image);
    if (result != Result::Ok) return result;

    // Only trusted native application binaries may reach this entry point.
    const ABI::HostInfo host = ABI::compatibility_host_info();
    ABI::ModuleInfo info = {};
    const auto entry = reinterpret_cast<ABI::QueryEntry>(image.entry);
    if (entry(&host, &info) != 0) {
        ElfLoader::unload(&image);
        return Result::Unsupported;
    }

    result = validate_manifest(info.manifest);
    if (result != Result::Ok || !valid_callbacks(image, info.callbacks)) {
        ElfLoader::unload(&image);
        return result != Result::Ok ? result : Result::InvalidArgument;
    }

    const auto& m = info.manifest;
    const auto& cb = info.callbacks;
    copy_string(record->name, m.name, sizeof(record->name));
    copy_string(record->title, m.window_title, sizeof(record->title));

    ApplicationDescriptor descriptor = {};
    descriptor.id = m.app_id;
    descriptor.name = record->name;
    descriptor.window_title = record->title;
    descriptor.icon = static_cast<IconId>(m.icon);
    descriptor.kind = static_cast<AppKind>(m.kind);
    descriptor.default_size = {static_cast<int32_t>(m.default_width), static_cast<int32_t>(m.default_height)};
    descriptor.compact_size = {static_cast<int32_t>(m.compact_width), static_cast<int32_t>(m.compact_height)};
    descriptor.state_size = m.state_size;
    descriptor.state_alignment = m.state_alignment;
    descriptor.show_in_dock = (m.flags & ABI::ShowInDock) != 0;
    descriptor.show_in_launcher = (m.flags & ABI::ShowInLauncher) != 0;
    descriptor.resizable = (m.flags & ABI::Resizable) != 0;
    descriptor.minimizable = (m.flags & ABI::Minimizable) != 0;
    descriptor.maximizable = (m.flags & ABI::Maximizable) != 0;
    descriptor.on_create = reinterpret_cast<decltype(descriptor.on_create)>(cb.on_create);
    descriptor.on_start = reinterpret_cast<decltype(descriptor.on_start)>(cb.on_start);
    descriptor.on_draw = reinterpret_cast<decltype(descriptor.on_draw)>(cb.on_draw);
    descriptor.on_event = reinterpret_cast<decltype(descriptor.on_event)>(cb.on_event);
    descriptor.on_update = cb.on_update ? reinterpret_cast<decltype(descriptor.on_update)>(cb.on_update) : nullptr;
    descriptor.on_close_request = cb.on_close_request ? reinterpret_cast<decltype(descriptor.on_close_request)>(cb.on_close_request) : nullptr;
    descriptor.on_destroy = reinterpret_cast<decltype(descriptor.on_destroy)>(cb.on_destroy);

    result = AM::register_app(descriptor);
    if (result != Result::Ok) {
        ElfLoader::unload(&image);
        return result;
    }

    record->image = image;
    record->id = m.app_id;
    record->abi_version = m.abi_version;
    record->used = true;
    *out_id = record->id;
    return Result::Ok;
}

Result ModuleManager::unload(AppId id) {
    if (operation_active) return Result::Busy;
    ModuleRecord* record = find_module(id);
    if (!record) return Result::NotFound;
    OperationGuard guard;

    // Remove every registry reference before releasing executable pages.
    const Result result = AM::unregister_app(id);
    if (result != Result::Ok) return result;
    if (!ElfLoader::unload(&record->image)) {
        // Preserve ownership metadata for diagnosis. Never expose dangling callbacks.
        record->used = false;
        return Result::Failed;
    }
    record->used = false;
    record->id = 0;
    record->abi_version = 0;
    return Result::Ok;
}

bool ModuleManager::query(AppId id, ModuleStatus* out) {
    if (!out) return false;
    *out = {};
    const ModuleRecord* record = find_module(id);
    if (!record) return false;
    *out = {record->id, record->image.allocation, record->image.image_size,
            record->abi_version, record->used};
    return true;
}

uint32_t ModuleManager::loaded_count() {
    uint32_t count = 0;
    for (uint32_t i = 0; i < Capacity; ++i) {
        if (modules[i].used) ++count;
    }
    return count;
}

} // namespace Loader
} // namespace YuanxiangOS
