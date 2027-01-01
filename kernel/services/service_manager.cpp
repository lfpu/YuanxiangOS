#include "service_manager.h"
#include "network_manager.h"
#include "logging_service.h"
#include "identity_service.h"
#include "watchdog_service.h"

#if defined(YUANXIANGOS_USE_LWIP) && !defined(YUANXIANGOS_LWIP_USER_PROBE)
#include "../net/lwip_port/ssh_service_manager.h"
#include "../net/lwip_port/http_service_manager.h"
#endif

namespace YuanxiangOS::Services::Manager {
namespace {
ServiceRegistry registry;
namespace L = YuanxiangOS::UserABI::Log;
ServiceStatus previous_status[MaxServices]{};
bool status_observed[MaxServices]{};

L::Source log_source(ServiceId id) {
    switch (id) {
        case SSH: return L::Source::SSH;
        case HTTP: return L::Source::HTTP;
        case NetworkService: return L::Source::Network;
        case LoggingService: return L::Source::Logging;
        case IdentityService: return L::Source::Identity;
        case WatchdogService: return L::Source::Watchdog;
        default: return L::Source::Runtime;
    }
}

void observe_services() {
    for (uint32_t i = 0; i < registry.count() && i < MaxServices; ++i) {
        ServiceId id = 0;
        const char* name = nullptr;
        ServiceStatus current{};
        if (!registry.enumerate(i, id, name) || !registry.inspect(id, current)) continue;
        const auto& prior = previous_status[i];
        if (!status_observed[i] || prior.state != current.state ||
            prior.enabled != current.enabled || prior.configured != current.configured ||
            prior.exit_code != current.exit_code || prior.pid != current.pid) {
            Logging::record(current.state == ServiceState::Failed ? L::Level::Error : L::Level::Info,
                log_source(id), L::Event::ServiceStateChanged, id,
                static_cast<int32_t>(current.state), current.exit_code);
            previous_status[i] = current;
            status_observed[i] = true;
        }
    }
}

#if defined(YUANXIANGOS_USE_LWIP) && !defined(YUANXIANGOS_LWIP_USER_PROBE)
namespace S = YuanxiangOS::Net::SSHService;

ServiceState convert_state(S::State state) {
    switch (state) {
        case S::State::Stopped: return ServiceState::Stopped;
        case S::State::Starting: return ServiceState::Starting;
        case S::State::Running: return ServiceState::Running;
        case S::State::Stopping: return ServiceState::Stopping;
        case S::State::Failed: return ServiceState::Failed;
    }
    return ServiceState::Failed;
}

ServiceStatus ssh_status() {
    const auto status = S::status();
    return {convert_state(status.state), S::deployment_configured(),
            S::deployment_enabled(), status.pid, status.exit_code};
}

void ssh_poll() {
#if !defined(YUANXIANGOS_SSH_SERVICE_FIXTURE)
    // Network readiness continues to gate actual SSH process creation.
    S::poll_deployment();
#endif
}
#endif
}

bool initialize() {
    if (registry.ready()) return true;
#if defined(YUANXIANGOS_USE_LWIP) && !defined(YUANXIANGOS_LWIP_USER_PROBE)
    // Preserve the public SSH enumeration index while polling Network first.
    if (!registry.add({SSH, "ssh", {ssh_poll, S::request_enabled, ssh_status}, {NetworkService}})) return false;
    S::initialize_deployment();
#endif
    Network::initialize();
    if (!registry.add({NetworkService, "network", {Network::poll, Network::request_enabled, Network::status}})) return false;
    if (!registry.add({LoggingService, "logging", {Logging::poll, Logging::request_enabled, Logging::status}})) return false;
    // Failed identity initialization must never grant management authority.
    // Keep the registry inspectable so the failure can be diagnosed locally.
    Identity::initialize();
    if (!registry.add({IdentityService, "identity", {Identity::poll, Identity::request_enabled, Identity::status}})) return false;
    if (!registry.add({WatchdogService, "watchdog", {Watchdog::poll, Watchdog::request_enabled, Watchdog::status}})) return false;
#if defined(YUANXIANGOS_USE_LWIP) && !defined(YUANXIANGOS_LWIP_USER_PROBE)
    namespace H = YuanxiangOS::Net::HTTPService;
    H::initialize();
    if (!registry.add({HTTP, "http", {H::poll, H::request_enabled, H::status}, {NetworkService}})) return false;
#endif
    if (!registry.seal()) return false;
    Logging::record(L::Level::Info, L::Source::Runtime, L::Event::ServiceRegistryReady,
                    registry.count());
    observe_services();
    return true;
}

bool ready() { return registry.ready(); }
uint32_t count() { return registry.ready() ? registry.count() : 0; }

bool enumerate(uint32_t index, ServiceId& id, const char*& name) {
    return registry.enumerate(index, id, name);
}

bool inspect(ServiceId id, ServiceStatus& output) {
    return registry.inspect(id, output);
}

bool request_enabled(ServiceId id, bool enabled) {
    return registry.request_enabled(id, enabled);
}

void poll() {
    if (registry.poll()) observe_services();
}

}
