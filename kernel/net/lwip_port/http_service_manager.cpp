#include "../../loader/supervised_manifest.h"
#include "http_service_manager.h"
#include "http_boot_policy.h"
#include "socket_service.h"
#include "adapter.h"
#include "../../boot/boot_info.h"
#include "../../process/process.h"
#include "../../process/execution_manager.h"
#include "../../fs.h"

namespace YuanxiangOS::Net::HTTPService {
namespace {
using Process::Manager;
using Services::ServiceState;
using Services::ServiceStatus;

bool initialized = false;
bool configured = false;
bool enabled = false;
bool attempted = false;
uint32_t pid = 0;
uint32_t exit_code = 0;
uint32_t startup_tick = 0;
ServiceState state = ServiceState::Stopped;
ServiceState after_stop = ServiceState::Stopped;
constexpr uint32_t StartupTimeout = 1000;

bool network_ready() {
    return Lwip::ready() && Lwip::connected() && Lwip::address();
}

void request_stop(ServiceState final_state, uint32_t code) {
    after_stop = final_state;
    exit_code = code;
    state = ServiceState::Stopping;
}

void reclaim() {
    if (!pid) {
        state = after_stop;
        return;
    }
    Process::ProcessInfo info{};
    if (!Manager::inspect(pid, info)) return;
    if (info.state != Process::State::Exited && info.state != Process::State::Faulted) {
        if (!Manager::terminate(pid, exit_code)) return;
    }
    if (!Process::ExecutionManager::reap(pid)) return;
    pid = 0;
    state = after_stop;
}

void start() {
    attempted = true;
    exit_code = 0;
    FS::Handle file{};
    if (!FS::open("/Applications/HTTPService.xap", &file) || !file.entry ||
        !file.entry->data || !file.entry->size) {
        state = ServiceState::Failed;
        exit_code = 1;
        return;
    }
    if (!Loader::validate_supervised_manifest(file.entry->data, file.entry->size,
            100u, UserABI::ApplicationType::Service)) {
        state = ServiceState::Failed;
        exit_code = 102;
        return;
    }
    if (Process::ExecutionManager::prepare_supervised(*file.entry, 100u,
            UserABI::ApplicationType::Service, pid) != Result::Ok) {
        state = ServiceState::Failed;
        exit_code = 102;
        return;
    }
    // No management capabilities, SSH configuration or GUI authority granted.
    if (!Sockets::authorize_listener(pid, HttpPolicy::Port) ||
        !Process::ExecutionManager::commit(pid)) {
        request_stop(ServiceState::Failed, 3);
        reclaim();
        return;
    }
    startup_tick = Manager::ticks();
    state = ServiceState::Starting;
}
}

void initialize() {
    if (initialized) return;
    initialized = true;
    const auto* boot = Boot::info();
    const char* command_line = boot && (boot->flags & (1u << 2)) && boot->cmdline
        ? reinterpret_cast<const char*>(static_cast<uintptr_t>(boot->cmdline)) : nullptr;
    const auto policy = HttpPolicy::parse(command_line);
    configured = policy == HttpPolicy::Mode::Enabled;
    enabled = configured;
    if (policy == HttpPolicy::Mode::Invalid) {
        state = ServiceState::Failed;
        exit_code = 6;
    }
}

bool request_enabled(bool requested) {
    // Even an authorized management client cannot override disabled boot policy.
    if (!initialized || !configured) return false;
    enabled = requested;
    if (requested) attempted = false;
    return true;
}

Services::ServiceStatus status() {
    return {state, configured, enabled, pid, exit_code};
}

void poll() {
    if (!initialized || !configured || !Manager::ready()) return;
    if (state == ServiceState::Stopping) {
        reclaim();
        return;
    }
    if (!enabled) {
        if (pid) {
            request_stop(ServiceState::Stopped, 0);
            reclaim();
        } else {
            state = ServiceState::Stopped;
            exit_code = 0;
        }
        return;
    }
    if (!pid) {
        if (!attempted && network_ready()) start();
        return;
    }
    Process::ProcessInfo info{};
    // A failed inspection may indicate unavailable ownership. Retain the PID
    // and resources rather than treating an uncertain process as reclaimed.
    if (!Manager::inspect(pid, info)) return;
    if (info.state == Process::State::Exited || info.state == Process::State::Faulted) {
        request_stop(ServiceState::Failed, info.exit_code);
        reclaim();
        return;
    }
    const bool listening = Sockets::listener_active(pid, HttpPolicy::Port);
    if (state == ServiceState::Starting) {
        if (listening) state = ServiceState::Running;
        else if (uint32_t(Manager::ticks() - startup_tick) >= StartupTimeout) {
            request_stop(ServiceState::Failed, 4);
            reclaim();
        }
    } else if (state == ServiceState::Running && !listening) {
        request_stop(ServiceState::Failed, 5);
        reclaim();
    }
}

}
