#include "application_discovery.h"
#include "application_registry.h"
#include "module_manager.h"
#include "user_elf_loader.h"
#include "user_manifest.h"
#include "../process/user_application.h"
#include "boot_modules.h"
#include "../fs.h"
#include "../apps/application_manager.h"
#include "../memory/physical_memory.h"
#include "../memory/memory_init.h"
#include "../port.h"

namespace GraphOS {
namespace Loader {
namespace {

using AM = ApplicationManager;
using Memory::PhysicalMemory;

void serial_char(char c) {
    for (uint32_t i = 0; i < 100000u; ++i) {
        if (inb(0x3FD) & 0x20u) {
            outb(0x3F8, static_cast<uint8_t>(c));
            return;
        }
    }
}

void serial_text(const char* text) {
    while (*text) serial_char(*text++);
}

void serial_number(uint32_t value) {
    char digits[10];
    uint32_t n = 0;
    do {
        digits[n++] = static_cast<char>('0' + value % 10u);
        value /= 10u;
    } while (value);
    while (n) serial_char(digits[--n]);
}

void metric(const char* name, uint32_t value) {
    serial_text(name);
    serial_number(value);
    serial_text("\r\n");
}

bool equal_pages(const Memory::PhysicalMemoryStats& a, const Memory::PhysicalMemoryStats& b) {
    return a.total_pages == b.total_pages && a.free_pages == b.free_pages &&
           a.reserved_pages == b.reserved_pages && a.allocated_pages == b.allocated_pages;
}

const FS::Entry* application_directory() {
    const auto* dir = FS::find("/Applications");
    return dir && dir->is_directory ? dir : nullptr;
}

bool read_header(const FS::Entry& entry) {
    if (!entry.name || !entry.data || entry.is_directory || entry.size < 52 || entry.size > MaxImageBytes)
        return false;
    char path[48];
    const char prefix[] = "/Applications/";
    uint32_t n = 0;
    for (uint32_t i = 0; prefix[i]; ++i) path[n++] = prefix[i];
    for (uint32_t i = 0; entry.name[i]; ++i) {
        if (n >= sizeof(path) - 1) return false;
        path[n++] = entry.name[i];
    }
    path[n] = 0;
    FS::Handle handle = {};
    if (!FS::open(path, &handle) || handle.entry != &entry) return false;
    uint8_t header[52];
    if (FS::read(&handle, header, sizeof(header)) != sizeof(header)) return false;
    for (uint32_t i = 0; i < sizeof(header); ++i) {
        if (header[i] != entry.data[i]) return false;
    }
    return header[0] == 0x7F && header[1] == 'E' && header[2] == 'L' && header[3] == 'F';
}

} // namespace

bool module_self_test() {
    if (!Memory::ready()) return false;
    const auto* dir = application_directory();
    if (!dir || !dir->child_count) {
        serial_text("[MODULE] SELF TEST SKIPPED: no boot applications\r\n");
        return true;
    }
    const auto baseline = PhysicalMemory::stats();
    const uint32_t registry_before = AM::registered_count();
    const uint32_t modules_before = ModuleManager::loaded_count();
    bool tested = false;
    for (uint32_t i = 0; i < dir->child_count; ++i) {
        const auto& file = dir->children[i];
        // Only the explicitly trusted legacy compatibility fixture may execute in Ring 0.
        if (&file != FS::find("/Applications/Counter.gapp")) continue;
        if (!read_header(file) || ElfLoader::validate(file.data, file.size) != Result::Ok) continue;
        AppId id = 0;
        if (ModuleManager::load_and_register(file.data, file.size, &id) != Result::Ok || !id)
            return false;
        bool ok = true;
        ModuleStatus status = {};
        const auto* descriptor = AM::find_descriptor(id);
        if (!descriptor || !ModuleManager::query(id, &status) || !status.loaded ||
            !status.image_address || !status.image_bytes) ok = false;
        if (AM::registered_count() != registry_before + 1 ||
            ModuleManager::loaded_count() != modules_before + 1) ok = false;
        const auto loaded = PhysicalMemory::stats();
        if (loaded.allocated_pages != baseline.allocated_pages + status.image_bytes / Memory::PageSize)
            ok = false;
        AppId duplicate = 0;
        if (ModuleManager::load_and_register(file.data, file.size, &duplicate) != Result::Duplicate || duplicate)
            ok = false;
        if (!equal_pages(loaded, PhysicalMemory::stats())) ok = false;
        if (ModuleManager::unload(id) != Result::Ok) return false;
        if (AM::find_descriptor(id) || ModuleManager::query(id, &status)) ok = false;
        if (ModuleManager::unload(id) != Result::NotFound) ok = false;
        if (AM::registered_count() != registry_before || ModuleManager::loaded_count() != modules_before)
            ok = false;
        if (!equal_pages(baseline, PhysicalMemory::stats())) ok = false;
        if (!ok) return false;
        tested = true;
    }
    serial_text(tested ? "[MODULE] SELF TEST PASS\r\n" : "[MODULE] SELF TEST FAILED: no valid application\r\n");
    return tested;
}

DiscoveryResult discover_executables() {
    DiscoveryResult result{};
    if (!Memory::ready()) return result;
    const auto* dir = application_directory();
    if (!dir) return result;
    auto& registry = application_registry();
    for (uint32_t i = 0; i < dir->child_count; ++i) {
        const auto& file = dir->children[i];
        if (file.is_directory) continue;
        // The trusted native Counter fixture is not a Ring3 executable.
        if (&file == FS::find("/Applications/Counter.gapp")) continue;
        ++result.discovered;
        const auto* existing = registry.find_executable(&file);
        if (existing && registry.verify_identity(*existing)) {
            ++result.registered;
            continue;
        }
        const auto status = registry.register_executable(file);
        if (status == Result::Ok) {
            ++result.registered;
        } else {
            ++result.rejected;
            serial_text("[REGISTRY] REJECTED /Applications/");
            serial_text(file.name ? file.name : "UNKNOWN");
            serial_text("\r\n");
        }
    }
    metric("[REGISTRY] discovered=", result.discovered);
    metric("[REGISTRY] registered=", result.registered);
    metric("[REGISTRY] rejected=", result.rejected);
    return result;
}

DiscoveryResult discover_applications() {
    DiscoveryResult result = {};
    if (!Memory::ready()) return result;
    const auto* dir = application_directory();
    if (!dir) return result;
    if (!UserManifest::self_test()) {
        serial_text("[MANIFEST] SELF TEST FAILED\r\n");
        return result;
    }
    serial_text("[MANIFEST] SELF TEST PASS\r\n");
    const auto* legacy_fixture = FS::find("/Applications/Counter.gapp");
    const auto* probe_fixture = FS::find("/Applications/UserProbe.gapp");
    for (uint32_t i = 0; i < dir->child_count; ++i) {
        const auto& file = dir->children[i];
        if (&file == legacy_fixture || file.is_directory) continue;
        if (&file == probe_fixture) {
            UserLoadPlan plan = {};
            serial_text(UserElfLoader::validate(file.data, file.size, plan)
                ? "[USERELF] VALIDATED /Applications/UserProbe.gapp\r\n"
                : "[USERELF] REJECTED /Applications/UserProbe.gapp\r\n");
            continue;
        }
        // ShellWorker is an internal executable, never a desktop application.
        if (&file == FS::find("/Applications/ShellWorker.gapp")) {
            UserLoadPlan plan = {};
            serial_text(UserElfLoader::validate(file.data, file.size, plan)
                ? "[TTY] SHELL WORKER ELF VALIDATED\r\n"
                : "[TTY] SHELL WORKER ELF REJECTED\r\n");
            continue;
        }
        // HTTPService is an independent background executable, never a GUI application.
        if (&file == FS::find("/Applications/HTTPService.gapp")) continue;
        // WebManagement is a supervisor-launched background service only.
        if (&file == FS::find("/Applications/WebManagement.gapp")) continue;
        // SSHService is a background service, not a desktop application.
        // Only the trusted service manager may provision its configuration
        // and authorize its listening socket.
        if (&file == FS::find("/Applications/SSHService.gapp")) {
            UserLoadPlan plan = {};
            serial_text(UserElfLoader::validate(file.data, file.size, plan)
                ? "[SERVICE] VALIDATED /Applications/SSHService.gapp\r\n"
                : "[SERVICE] REJECTED /Applications/SSHService.gapp\r\n");
            continue;
        }
        ++result.discovered;
        AppId id = 0;
        if (!read_header(file) || Process::UserApplication::register_app(file, &id) != Result::Ok) {
            ++result.rejected;
            serial_text("[APP] REJECTED /Applications/");
            serial_text(file.name ? file.name : "UNKNOWN");
            serial_text("\r\n");
            continue;
        }
        ++result.registered;
        serial_text("[USERAPP] REGISTERED /Applications/");
        serial_text(file.name);
        serial_text("\r\n");
        metric("[APP] id=", id);
        metric("[APP] abi_version=", UserABI::Version);
    }
    metric("[APP] discovered=", result.discovered);
    metric("[APP] registered=", result.registered);
    metric("[APP] rejected=", result.rejected);
    return result;
}

} // namespace Loader
} // namespace GraphOS
