#include "../../kernel/platform/smp_fixture_authorization.h"
#include <cassert>
#include <cstdio>

using GraphOS::Platform::SmpFixture::requested;
using GraphOS::Platform::SmpFixture::tlb_timeout_mode;
using GraphOS::Platform::SmpFixture::TlbTimeoutMode;

int main() {
    const char* accepted[] = {
        "graphos.ap_startup=smp-sync graphos.smp_acceptance=1",
        "graphos.smp_acceptance=1 graphos.ap_startup=smp-sync",
        "graphos.irq=apic graphos.ap_startup=smp-sync graphos.smp_acceptance=1 graphos.runtime_probe=1",
        " \tgraphos.ap_startup=smp-sync\r\ngraphos.smp_acceptance=1 "
    };
    for (const auto* text : accepted) assert(requested(text));
    const char* rejected[] = {
        nullptr,
        "",
        "graphos.ap_startup=smp-sync",
        "graphos.smp_acceptance=1",
        "graphos.ap_startup=fixture graphos.smp_acceptance=1",
        "graphos.ap_startup=execute graphos.smp_acceptance=1",
        "graphos.ap_startup=timeout graphos.smp_acceptance=1",
        "graphos.ap_startup=multi-prepare graphos.smp_acceptance=1",
        "graphos.ap_startup=multi-memory graphos.smp_acceptance=1",
        "graphos.ap_startup=multi-context graphos.smp_acceptance=1",
        "graphos.ap_startup=multi-execute graphos.smp_acceptance=1",
        "graphos.ap_startup=multi-timeout graphos.smp_acceptance=1",
        "graphos.ap_startup=smp-sync graphos.smp_acceptance=0",
        "graphos.ap_startup=smp-sync graphos.smp_acceptance=01",
        "graphos.ap_startup=smp-sync graphos.smp_acceptance",
        "graphos.ap_startup=smp-sync-invalid graphos.smp_acceptance=1",
        "graphos.ap_startup=smp-sync graphos.smp_acceptance=1-invalid",
        "graphos.ap_startup=smp-sync graphos.ap_startup=smp-sync graphos.smp_acceptance=1",
        "graphos.ap_startup=smp-sync graphos.ap_startup=multi-execute graphos.smp_acceptance=1",
        "graphos.ap_startup=smp-sync graphos.smp_acceptance=1 graphos.smp_acceptance=1",
        "graphos.ap_startup=smp-sync graphos.smp_acceptance=1 graphos.smp_acceptance=0",
        "graphos.ap_startup=smp-sync graphos.smp_acceptance_extra=1",
        "graphos.ap_startup=smp-sync graphos.smp_acceptance=1 graphos.ap_startup_extra=1",
        "other.graphos.ap_startup=smp-sync graphos.smp_acceptance=1"
    };
    for (const auto* text : rejected) assert(!requested(text));
    assert(tlb_timeout_mode(nullptr) == TlbTimeoutMode::Disabled);
    assert(tlb_timeout_mode(accepted[0]) == TlbTimeoutMode::Disabled);
    const char* timeout = "graphos.ap_startup=smp-sync graphos.smp_acceptance=1 graphos.smp_tlb_timeout=1";
    assert(requested(timeout));
    assert(tlb_timeout_mode(timeout) == TlbTimeoutMode::Enabled);
    assert(!requested("graphos.smp_tlb_timeout=1"));
    const char* invalid_timeout[] = {
        "graphos.ap_startup=smp-sync graphos.smp_acceptance=1 graphos.smp_tlb_timeout",
        "graphos.ap_startup=smp-sync graphos.smp_acceptance=1 graphos.smp_tlb_timeout=0",
        "graphos.ap_startup=smp-sync graphos.smp_acceptance=1 graphos.smp_tlb_timeout=01",
        "graphos.ap_startup=smp-sync graphos.smp_acceptance=1 graphos.smp_tlb_timeout=1-invalid",
        "graphos.ap_startup=smp-sync graphos.smp_acceptance=1 graphos.smp_tlb_timeout_extra=1",
        "graphos.ap_startup=smp-sync graphos.smp_acceptance=1 graphos.smp_tlb_timeout=1 graphos.smp_tlb_timeout=1",
        "graphos.ap_startup=smp-sync graphos.smp_acceptance=1 graphos.smp_tlb_timeout=1 graphos.smp_tlb_timeout=0"
    };
    for (const auto* text : invalid_timeout) {
        assert(!requested(text));
        assert(tlb_timeout_mode(text) == TlbTimeoutMode::Invalid);
    }
    std::puts("[PASS] Strict TLB timeout authorization: absent, enabled, malformed, duplicate and missing prerequisites");
    std::printf("[PASS] Independent SMP runtime authorization %zu/%zu; all existing AP modes denied\n",
                sizeof(accepted) / sizeof(accepted[0]) + sizeof(rejected) / sizeof(rejected[0]),
                sizeof(accepted) / sizeof(accepted[0]) + sizeof(rejected) / sizeof(rejected[0]));
}
