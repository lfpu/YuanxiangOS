#include "../../kernel/net/rx_wake_policy.h"
#include <cassert>
#include <cstdio>

using namespace YuanxiangOS::Net;

int main() {
    RxWakeState state{};
    assert(rx_wake_delay(state,0)==UINT64_MAX);
    state.active=true;
    assert(rx_wake_delay(state,0)==10000000ULL);
    state.interrupt_mode=true;
    state.last_scan_ms=100;
    assert(rx_wake_delay(state,100000000ULL)==20000000ULL);
    assert(rx_wake_delay(state,105500000ULL)==14500000ULL);
    assert(rx_wake_delay(state,119999999ULL)==1);
    assert(rx_wake_delay(state,120000000ULL)==0);
    assert(rx_wake_delay(state,121000000ULL)==0);
    std::puts("[PASS] Inactive, polling and exact RX watchdog boundary");

    state.pending=true;
    assert(rx_wake_delay(state,100000000ULL)==0);
    state.pending=false;
    state.fault=true;
    assert(rx_wake_delay(state,100000000ULL)==0);
    state.fault=false;
    assert(rx_wake_delay(state,99000000ULL)==0);
    assert(rx_wake_delay(state,UINT64_MAX)==0);
    state.interrupt_mode=false;
    assert(rx_wake_delay(state,100000000ULL)==10000000ULL);
    std::puts("[PASS] IRQ pending, fault, invalid clock and polling fallback");
    std::puts("[PASS] RX wake policy acceptance 2/2");
}
