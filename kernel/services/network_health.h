#ifndef YUANXIANGOS_NETWORK_HEALTH_H
#define YUANXIANGOS_NETWORK_HEALTH_H

#include "network_manager.h"

namespace YuanxiangOS::Services::Network {

constexpr Health classify(bool adapter, bool stack, bool connected, uint32_t address) {
    if (!adapter) return Health::NoAdapter;
    if (!stack) return Health::StackUnavailable;
    if (!connected) return Health::LinkDown;
    if (!address) return Health::WaitingAddress;
    return Health::Ready;
}

constexpr ServiceStatus service_status(const Snapshot& info) {
    switch (info.health) {
        case Health::NoAdapter:
            return {ServiceState::Stopped, false, false, 0, 0};
        case Health::StackUnavailable:
            return {ServiceState::Failed, false, false, 0, static_cast<uint32_t>(info.health)};
        case Health::LinkDown:
        case Health::WaitingAddress:
            return {ServiceState::Starting, true, true, 0, 0};
        case Health::Ready:
            return {ServiceState::Running, true, true, 0, 0};
    }
    return {ServiceState::Failed, false, false, 0, 0xffffffffu};
}

// Network infrastructure is not a restartable application service.
// Both enable and disable requests are deliberately rejected.
constexpr bool control_allowed(bool) { return false; }

}
#endif
