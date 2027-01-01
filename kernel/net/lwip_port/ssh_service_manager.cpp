#include "../../loader/supervised_manifest.h"
#include "ssh_service_manager.h"
#include "../ssh_management_policy.h"
#include "../../boot/boot_info.h"
#include "adapter.h"
#include "socket_service.h"
#include "../../fs.h"
#include "../../loader/boot_modules.h"
#include "../../process/process.h"
#include "../../process/capabilities.h"
#include "../../process/execution_manager.h"

namespace YuanxiangOS::Net::SSHService {
namespace {
using Process::Manager;
Status current = {State::Stopped, 0, 0, 0};
uint32_t startup_tick = 0;
constexpr uint32_t StartupTimeout = 1000;

bool reclaim() {
    if (!current.pid) return true;
    if (!Process::ExecutionManager::reap(current.pid)) return false;
    current.pid = 0;
    current.port = 0;
    return true;
}
}

namespace {
SSHConfig::Configuration deployment = {};
bool deployment_loaded = false;
bool configured = false;
bool enabled = false;
bool attempted = false;
}

void initialize_deployment() {
    if (deployment_loaded) return;
    deployment_loaded = true;
    if (!Loader::BootModules::take_ssh_configuration(&deployment, sizeof(deployment))) return;
    if (!SSHConfig::provision(deployment)) {
        volatile uint8_t* data = reinterpret_cast<volatile uint8_t*>(&deployment);
        for (uint32_t i = 0; i < sizeof(deployment); ++i) data[i] = 0;
        return;
    }
    SSHConfig::clear();
    configured = true;
    enabled = true;
}

bool deployment_configured() { return configured; }
bool deployment_enabled() { return enabled; }

uint32_t remote_management_capabilities(uint32_t owner) {
    namespace C = Process::Capability;
    if (!configured || !enabled || !owner || current.pid != owner ||
        current.state != State::Running) return C::None;
    const auto* boot = Boot::info();
    const char* command_line = boot && (boot->flags & (1u << 2)) && boot->cmdline
        ? reinterpret_cast<const char*>(static_cast<uintptr_t>(boot->cmdline)) : nullptr;
    const auto mode = SSHManagementPolicy::parse(command_line);
    if (!SSHManagementPolicy::inspect_allowed(mode)) return C::None;
    uint32_t granted = C::RemoteManagement | C::ServiceInspect | C::LogInspect;
    if (SSHManagementPolicy::control_allowed(mode)) granted |= C::ServiceControl;
    return granted;
}

bool request_enabled(bool requested) {
    if (!configured) return false;
    enabled = requested;
    attempted = false;
    return true;
}

void poll_deployment() {
    poll();
    if (!configured) return;
    if (!enabled) {
        if (current.pid) stop();
        return;
    }
    if (attempted || current.pid || !Lwip::ready() || !Lwip::connected() || !Lwip::address()) return;
    attempted = true;
    if (!start(deployment) && !current.pid) {
        current = {State::Failed, 0, 0, 6};
    }
}

Status status() { return current; }

bool start(const SSHConfig::Configuration& configuration) {
    if (current.pid || (current.state != State::Stopped && current.state != State::Failed)) return false;
    if (!Lwip::ready() || !Lwip::connected() || !Lwip::address()) return false;
    FS::Handle file = {};
    if (!FS::open("/Applications/SSHService.xap", &file) || !file.entry || !file.entry->data || !file.entry->size) return false;
    if (!Loader::validate_supervised_manifest(file.entry->data, file.entry->size,
            101u, UserABI::ApplicationType::Service)) return false;
    if (!SSHConfig::provision(configuration)) return false;
    current = {State::Starting, 0, static_cast<uint16_t>(configuration.port), 0};
    startup_tick = Manager::ticks();
    if (Process::ExecutionManager::prepare_supervised(*file.entry, 101u,
            UserABI::ApplicationType::Service, current.pid) != Result::Ok) {
        SSHConfig::clear();
        current = {State::Failed, 0, 0, 1};
        return false;
    }
    if (!SSHConfig::bind_owner(current.pid) ||
        !Sockets::authorize_listener(current.pid, current.port) ||
        !Process::ExecutionManager::commit(current.pid)) {
        SSHConfig::clear();
        Sockets::release_owner(current.pid);
        current.state = State::Stopping;
        current.exit_code = 2;
        if (Manager::terminate(current.pid, 2) && reclaim()) current.state = State::Failed;
        return false;
    }
    return true;
}

bool stop() {
    if (!current.pid) {
        current = {State::Stopped, 0, 0, 0};
        return true;
    }
    current.state = State::Stopping;
    if (!Manager::terminate(current.pid, 0)) return false;
    if (!reclaim()) return false;
    current = {State::Stopped, 0, 0, 0};
    return true;
}

void poll() {
    if (!current.pid) return;
    if (current.state == State::Failed) {
        reclaim();
        return;
    }
    if (current.state == State::Stopping) {
        stop();
        return;
    }
    Process::ProcessInfo info = {};
    if (!Manager::inspect(current.pid, info)) {
        Sockets::release_owner(current.pid);
        SSHConfig::release_owner(current.pid);
        current = {State::Failed, 0, 0, 3};
        return;
    }
    if (info.state == Process::State::Exited || info.state == Process::State::Faulted) {
        current.state = State::Failed;
        current.exit_code = info.exit_code;
        reclaim();
        return;
    }
    const bool listening = Sockets::listener_active(current.pid, current.port);
    if (current.state == State::Starting) {
        if (listening) {
            current.state = State::Running;
        } else if (uint32_t(Manager::ticks() - startup_tick) >= StartupTimeout) {
            if (Manager::terminate(current.pid, 4)) {
                current.state = State::Failed;
                current.exit_code = 4;
                reclaim();
            }
        }
    } else if (current.state == State::Running && !listening) {
        if (Manager::terminate(current.pid, 5)) {
            current.state = State::Failed;
            current.exit_code = 5;
            reclaim();
        }
    }
}
}
