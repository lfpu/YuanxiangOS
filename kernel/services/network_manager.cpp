#include "network_manager.h"
#include "network_health.h"
#include "../net/link.h"
#include "../net/ipv4.h"
#if defined(YUANXIANGOS_USE_LWIP)
#include "../net/lwip_port/adapter.h"
#endif

namespace YuanxiangOS::Services::Network {
namespace {
Snapshot current{};
bool initialized = false;

void refresh() {
    Snapshot next{};
    next.adapter_present = Net::Link::ready();
#if defined(YUANXIANGOS_USE_LWIP)
    next.stack_ready = Net::Lwip::ready();
    next.connected = Net::Lwip::connected();
    next.address = Net::Lwip::address();
    next.netmask = Net::Lwip::netmask();
    next.gateway = Net::Lwip::gateway();
#else
    next.address = Net::IPv4::address();
    next.netmask = Net::IPv4::netmask();
    next.gateway = Net::IPv4::gateway();
    next.stack_ready = next.adapter_present && next.address != 0;
    next.connected = next.adapter_present && Net::Link::link_up();
#endif
    next.health = classify(next.adapter_present, next.stack_ready, next.connected, next.address);
    next.transitions = current.transitions;
    if (initialized && (current.health != next.health || current.address != next.address ||
                        current.netmask != next.netmask || current.gateway != next.gateway)) {
        if (next.transitions != UINT64_MAX) ++next.transitions;
    }
    current = next;
}
}

void initialize() {
    if (initialized) return;
    refresh();
    initialized = true;
}

void poll() {
    if (!initialized) return;
    // Sole runtime owner of network protocol processing. Preserve the
    // existing receive budget, DHCP timeouts and device IRQ fallback.
#if defined(YUANXIANGOS_USE_LWIP)
    Net::Lwip::poll();
#else
    Net::IPv4::poll();
#endif
    refresh();
}

Snapshot snapshot() { return current; }
ServiceStatus status() { return service_status(current); }
bool request_enabled(bool enabled) { return control_allowed(enabled); }

}
