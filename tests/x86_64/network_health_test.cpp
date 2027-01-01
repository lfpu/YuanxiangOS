#include "../../kernel/services/network_health.h"
#include <cassert>
#include <cstdio>

using namespace YuanxiangOS::Services;
using namespace YuanxiangOS::Services::Network;

int main() {
    constexpr uint32_t IP = 0x0a00020fu;
    assert(classify(false, false, false, 0) == Health::NoAdapter);
    assert(classify(false, true, true, IP) == Health::NoAdapter);
    assert(classify(true, false, true, IP) == Health::StackUnavailable);
    assert(classify(true, true, false, IP) == Health::LinkDown);
    assert(classify(true, true, true, 0) == Health::WaitingAddress);
    assert(classify(true, true, true, IP) == Health::Ready);
    Snapshot info{};
    info.health = Health::NoAdapter;
    auto status = service_status(info);
    assert(status.state == ServiceState::Stopped && !status.enabled && !status.configured);
    info.health = Health::StackUnavailable;
    status = service_status(info);
    assert(status.state == ServiceState::Failed && status.exit_code == 2);
    info.health = Health::LinkDown;
    assert(service_status(info).state == ServiceState::Starting);
    info.health = Health::WaitingAddress;
    assert(service_status(info).state == ServiceState::Starting);
    info.health = Health::Ready;
    status = service_status(info);
    assert(status.state == ServiceState::Running && status.enabled && status.configured && !status.pid);
    assert(!control_allowed(true) && !control_allowed(false));
    std::puts("PASS: network infrastructure classification, service status and control rejection");
    return 0;
}
