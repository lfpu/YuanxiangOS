#include "user_application.h"
#include "process.h"
#include "execution_manager.h"
#include "startup_context.h"
#if defined(__x86_64__)
#if defined(YUANXIANGOS_SERVICE_MANAGER)
#include "../services/identity_service.h"
#else
#include "../security/trusted_application.h"
#include "trusted_app_digest.h"
#endif
#endif
#include "gui_ipc.h"
#include "../loader/user_elf_loader.h"
#include "../loader/user_manifest.h"
#include "../loader/application_registry.h"
#include "../loader/application_execution_policy.h"
#include "../apps/application_manager.h"
#include "../apps/app_services.h"
#include "../apps/app_event.h"
#include "../memory/physical_memory.h"
#include "../port.h"

namespace YuanxiangOS {
namespace Process {
namespace {

struct BridgeState {
    uint32_t pid;
    Memory::PhysicalMemoryStats memory_before;
    Memory::PhysicalMemoryStats memory_loaded;
};

const Loader::ApplicationRegistry::Entry* lookup(AppId id) {
    const auto* entry = Loader::application_registry().find(id);
    if (!entry || !(entry->manifest.execution_modes & UserABI::GuiMode)) return nullptr;
    return entry;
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
    Result prepared;
    if (entry->manifest.application_type == UserABI::ApplicationType::DualMode) {
        const char* argv[] = {entry->manifest.command};
        const char* envp[] = {"PATH=/Applications"};
        const StartupRequest startup{context.app_id, UserABI::GuiMode, 1, argv, 1, envp, "/", 0, 0, 0, 0};
        prepared = ExecutionManager::prepare(startup, state->pid);
    } else {
        prepared = ExecutionManager::prepare(context.app_id, UserABI::GuiMode, 0, state->pid);
    }
    if (prepared != Result::Ok) return prepared;
    if (!GuiIPC::attach(state->pid, context)) {
        if (ExecutionManager::cancel(state->pid, 1))
            state->pid = 0;
        return Result::Failed;
    }
#if defined(__x86_64__)
    // Verify the actual immutable executable, never its name or manifest ID.
#if defined(YUANXIANGOS_SERVICE_MANAGER)
    const auto capabilities = Services::Identity::authorize_terminal(
        entry->executable->data, entry->executable->size);
#else
    auto capabilities = Security::executable_capabilities(
        entry->executable->data, entry->executable->size,
        Security::TrustedApp::TerminalBytes, Security::TrustedApp::TerminalDigest,
        Capability::ServiceInspect | Capability::ServiceControl | Capability::LogInspect | Capability::ApplicationLaunch);
    if (capabilities == Capability::None) {
        capabilities = Security::executable_capabilities(
            entry->executable->data, entry->executable->size,
            Security::TrustedApp::LogViewerBytes, Security::TrustedApp::LogViewerDigest,
            Capability::LogInspect);
    }
#endif
    if (capabilities != Capability::None) {
        if (!Manager::grant_capabilities(state->pid, capabilities)) {
            GuiIPC::detach(state->pid);
            if (ExecutionManager::cancel(state->pid, 1))
                state->pid = 0;
            return Result::Failed;
        }
        if (Capability::permits(capabilities, Capability::ServiceControl))
            serial_text("[CAPABILITY] TRUSTED TERMINAL SERVICE MANAGEMENT GRANTED\r\n");
        else if (Capability::permits(capabilities, Capability::LogInspect))
            serial_text("[CAPABILITY] TRUSTED LOG VIEWER READ ONLY GRANTED\r\n");
    }
#endif
    // Publish execution only after GUI attachment and trusted capability
    // provisioning have both succeeded.
    if (!ExecutionManager::commit(state->pid)) {
        GuiIPC::detach(state->pid);
        if (ExecutionManager::cancel(state->pid, 1))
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
    // Execution ownership survives destruction of the presentation object.
    // Failed cancellation remains tracked for retry in the runtime loop.
    const bool ok = ExecutionManager::cancel(pid, 0);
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
    const auto& registry = Loader::application_registry();
    const auto* slot = registry.find_executable(&executable);
    if (!slot || !registry.verify_identity(*slot)) return Result::InvalidArgument;
    const auto& manifest = slot->manifest;
    if ((manifest.application_type != UserABI::ApplicationType::Gui &&
         manifest.application_type != UserABI::ApplicationType::DualMode) ||
        !(manifest.execution_modes & UserABI::GuiMode)) return Result::InvalidArgument;
    if (ApplicationManager::find_descriptor(manifest.app_id)) return Result::Duplicate;
    ApplicationDescriptor descriptor = {};
    descriptor.id = manifest.app_id;
    descriptor.name = slot->manifest.name;
    descriptor.window_title = slot->manifest.window_title;
    descriptor.icon = manifest.app_id == 6u ? IconId::Terminal :
        manifest.app_id == 20u ? IconId::LogViewer : IconId::Generic;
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
    if (result == Result::Ok && registered_id) *registered_id = manifest.app_id;
    return result;
}

AppId UserApplication::registered_id_for(const FS::Entry* executable) {
    if (!executable || executable->is_directory || !executable->data) return 0;
    const auto& registry = Loader::application_registry();
    const auto* entry = registry.find_executable(executable);
    if (!entry || !registry.verify_identity(*entry)) return 0;
    const auto* descriptor = ApplicationManager::find_descriptor(entry->manifest.app_id);
    // Reject stale presentation registrations or descriptors from another owner.
    if (!descriptor || descriptor->on_start != on_start ||
        descriptor->name != entry->manifest.name ||
        !descriptor->show_in_launcher) return 0;
    return descriptor->id;
}

void UserApplication::flush_pending() { GuiIPC::flush_pending(); }

}
}
