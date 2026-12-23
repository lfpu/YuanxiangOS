#include "user_application.h"
#include "process.h"
#include "gui_ipc.h"
#include "../loader/user_elf_loader.h"
#include "../loader/user_manifest.h"
#include "../apps/application_manager.h"
#include "../apps/app_services.h"
#include "../apps/app_event.h"
#include "../memory/physical_memory.h"
#include "../port.h"

namespace GraphOS {
namespace Process {
namespace {

struct BridgeState {
    uint32_t pid;
    Memory::PhysicalMemoryStats memory_before;
    Memory::PhysicalMemoryStats memory_loaded;
};

struct RegisteredUserApp {
    const FS::Entry* executable;
    UserABI::Manifest manifest;
};

RegisteredUserApp registry[ApplicationManager::RegistryCapacity] = {};

const RegisteredUserApp* lookup(AppId id) {
    for (const auto& entry : registry) {
        if (entry.executable && entry.manifest.app_id == id) return &entry;
    }
    return nullptr;
}

void serial_text(const char* text) {
    while (*text) {
        for (uint32_t i = 0; i < 100000u; ++i) {
            if (inb(0x3FD) & 0x20u) {
                outb(0x3F8, static_cast<uint8_t>(*text));
                break;
            }
        }
        ++text;
    }
}

void lifecycle_log(AppId id, const char* message) {
    serial_text("[USERAPP] ");
    const auto* entry = lookup(id);
    const char* name = entry ? entry->manifest.name : "UNKNOWN";
    while (*name) {
        char ch = *name++;
        if (ch >= 'a' && ch <= 'z') ch -= 'a' - 'A';
        const char token[2] = {ch, 0};
        serial_text(token);
    }
    serial_text(" ");
    serial_text(message);
    serial_text("\r\n");
}

BridgeState* bridge(Application& app) {
    return static_cast<BridgeState*>(app.state);
}

Result on_create(Application& app, ApplicationContext& context) {
    auto* state = bridge(app);
    if (!state || !lookup(context.app_id)) return Result::InvalidArgument;
    state->pid = 0;
    return Result::Ok;
}

Result on_start(Application& app, ApplicationContext& context) {
    auto* state = bridge(app);
    const auto* entry = lookup(context.app_id);
    if (!state || !entry || state->pid) return Result::InvalidArgument;
    state->memory_before = Memory::PhysicalMemory::stats();
    state->pid = Manager::create_elf_process(entry->executable->data, entry->executable->size);
    if (!state->pid) return Result::Failed;
    if (!GuiIPC::attach(state->pid, context)) {
        Manager::terminate(state->pid, 1);
        Manager::reap(state->pid);
        state->pid = 0;
        return Result::Failed;
    }
    state->memory_loaded = Memory::PhysicalMemory::stats();
    lifecycle_log(context.app_id, "PROCESS STARTED");
    return Result::Ok;
}

void sync_client(uint32_t pid, const ApplicationContext& context) {
    if (!pid || !context.services) return;
    WindowInfo info = {};
    if (context.services->query_window(context, &info) == Result::Ok)
        GuiIPC::update_client(pid, info);
}

void on_draw(Application& app, const ApplicationContext& context, const DrawContext&) {
    auto* state = bridge(app);
    if (!state || !state->pid) return;
    sync_client(state->pid, context);
    context.services->fill_rect(context, {0, 0, 8192, 8192}, 0xF5F5F7u);
    GuiIPC::replay(state->pid, context);
}

void on_event(Application& app, ApplicationContext& context, const AppEvent& event) {
    auto* state = bridge(app);
    if (!state || !state->pid) return;
    sync_client(state->pid, context);
    GuiIPC::enqueue(state->pid, event);
}

void on_update(Application& app, ApplicationContext& context) {
    auto* state = bridge(app);
    if (!state || !state->pid) return;
    ProcessInfo info = {};
    if (!Manager::inspect(state->pid, info) ||
        info.state == State::Faulted || info.state == State::Exited) {
        lifecycle_log(context.app_id, "PROCESS STOPPED");
        context.services->request_close(context);
        return;
    }
    sync_client(state->pid, context);
}

bool on_close_request(Application&, ApplicationContext&) { return true; }

void on_destroy(Application& app, ApplicationContext& context) {
    auto* state = bridge(app);
    if (!state || !state->pid) return;
    const uint32_t pid = state->pid;
    GuiIPC::detach(pid);
    const auto before_reap = Memory::PhysicalMemory::stats();
    const bool ok = Manager::terminate(pid, 0) && Manager::reap(pid);
    const auto after_reap = Memory::PhysicalMemory::stats();
    const uint32_t expected_pages = state->memory_loaded.allocated_pages - state->memory_before.allocated_pages;
    ProcessInfo stale = {};
    const bool reclaimed = ok && expected_pages > 0 &&
        before_reap.allocated_pages >= after_reap.allocated_pages &&
        before_reap.allocated_pages - after_reap.allocated_pages == expected_pages &&
        after_reap.free_pages >= before_reap.free_pages &&
        after_reap.free_pages - before_reap.free_pages == expected_pages &&
        !Manager::inspect(pid, stale);
    lifecycle_log(context.app_id, reclaimed ? "MEMORY RECLAIM PASS" : "MEMORY RECLAIM FAILED");
    if (!ok) {
        lifecycle_log(context.app_id, "CLEANUP FAILED");
        return;
    }
    state->pid = 0;
    lifecycle_log(context.app_id, "PROCESS RECLAIMED");
}

}

Result UserApplication::register_app(const FS::Entry& executable, AppId* registered_id) {
    if (registered_id) *registered_id = 0;
    if (executable.is_directory || !executable.data) return Result::InvalidArgument;
    UserABI::Manifest manifest = {};
    if (!Loader::UserManifest::read(executable.data, executable.size, manifest)) return Result::InvalidArgument;
    if (lookup(manifest.app_id) || ApplicationManager::find_descriptor(manifest.app_id)) return Result::Duplicate;
    RegisteredUserApp* slot = nullptr;
    for (auto& entry : registry) {
        if (!entry.executable) { slot = &entry; break; }
    }
    if (!slot) return Result::CapacityExceeded;
    slot->manifest = manifest;
    ApplicationDescriptor descriptor = {};
    descriptor.id = manifest.app_id;
    descriptor.name = slot->manifest.name;
    descriptor.window_title = slot->manifest.window_title;
    descriptor.icon = manifest.app_id == 6u ? IconId::Terminal : IconId::Generic;
    descriptor.kind = AppKind::NormalWindow;
    descriptor.default_size = {static_cast<int32_t>(manifest.default_width), static_cast<int32_t>(manifest.default_height)};
    descriptor.compact_size = {static_cast<int32_t>(manifest.compact_width), static_cast<int32_t>(manifest.compact_height)};
    descriptor.state_size = sizeof(BridgeState);
    descriptor.state_alignment = alignof(BridgeState);
    descriptor.show_in_dock = (manifest.flags & UserABI::ShowInDock) != 0;
    descriptor.show_in_launcher = (manifest.flags & UserABI::ShowInLauncher) != 0;
    descriptor.resizable = (manifest.flags & UserABI::Resizable) != 0;
    descriptor.minimizable = (manifest.flags & UserABI::Minimizable) != 0;
    descriptor.maximizable = (manifest.flags & UserABI::Maximizable) != 0;
    descriptor.on_create = on_create;
    descriptor.on_start = on_start;
    descriptor.on_draw = on_draw;
    descriptor.on_event = on_event;
    descriptor.on_update = on_update;
    descriptor.on_close_request = on_close_request;
    descriptor.on_destroy = on_destroy;
    const Result result = ApplicationManager::register_app(descriptor);
    if (result == Result::Ok) {
        slot->executable = &executable;
        if (registered_id) *registered_id = manifest.app_id;
    } else {
        slot->manifest = {};
    }
    return result;
}

void UserApplication::flush_pending() { GuiIPC::flush_pending(); }

}
}
