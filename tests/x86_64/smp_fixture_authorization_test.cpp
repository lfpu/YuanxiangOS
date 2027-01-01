#include "../../kernel/platform/smp_fixture_authorization.h"
#include <cassert>
#include <cstdio>

using YuanxiangOS::Platform::SmpFixture::requested;
using YuanxiangOS::Platform::SmpFixture::tlb_timeout_mode;
using YuanxiangOS::Platform::SmpFixture::TlbTimeoutMode;

int main() {
    const char* accepted[] = {
        "yuanxiangos.ap_startup=smp-sync yuanxiangos.smp_acceptance=1",
        "yuanxiangos.smp_acceptance=1 yuanxiangos.ap_startup=smp-sync",
        "yuanxiangos.irq=apic yuanxiangos.ap_startup=smp-sync yuanxiangos.smp_acceptance=1 yuanxiangos.runtime_probe=1",
        " \tyuanxiangos.ap_startup=smp-sync\r\nyuanxiangos.smp_acceptance=1 "
    };
    for (const auto* text : accepted) assert(requested(text));
    const char* rejected[] = {
        nullptr,
        "",
        "yuanxiangos.ap_startup=smp-sync",
        "yuanxiangos.smp_acceptance=1",
        "yuanxiangos.ap_startup=fixture yuanxiangos.smp_acceptance=1",
        "yuanxiangos.ap_startup=execute yuanxiangos.smp_acceptance=1",
        "yuanxiangos.ap_startup=timeout yuanxiangos.smp_acceptance=1",
        "yuanxiangos.ap_startup=multi-prepare yuanxiangos.smp_acceptance=1",
        "yuanxiangos.ap_startup=multi-memory yuanxiangos.smp_acceptance=1",
        "yuanxiangos.ap_startup=multi-context yuanxiangos.smp_acceptance=1",
        "yuanxiangos.ap_startup=multi-execute yuanxiangos.smp_acceptance=1",
        "yuanxiangos.ap_startup=multi-timeout yuanxiangos.smp_acceptance=1",
        "yuanxiangos.ap_startup=smp-sync yuanxiangos.smp_acceptance=0",
        "yuanxiangos.ap_startup=smp-sync yuanxiangos.smp_acceptance=01",
        "yuanxiangos.ap_startup=smp-sync yuanxiangos.smp_acceptance",
        "yuanxiangos.ap_startup=smp-sync-invalid yuanxiangos.smp_acceptance=1",
        "yuanxiangos.ap_startup=smp-sync yuanxiangos.smp_acceptance=1-invalid",
        "yuanxiangos.ap_startup=smp-sync yuanxiangos.ap_startup=smp-sync yuanxiangos.smp_acceptance=1",
        "yuanxiangos.ap_startup=smp-sync yuanxiangos.ap_startup=multi-execute yuanxiangos.smp_acceptance=1",
        "yuanxiangos.ap_startup=smp-sync yuanxiangos.smp_acceptance=1 yuanxiangos.smp_acceptance=1",
        "yuanxiangos.ap_startup=smp-sync yuanxiangos.smp_acceptance=1 yuanxiangos.smp_acceptance=0",
        "yuanxiangos.ap_startup=smp-sync yuanxiangos.smp_acceptance_extra=1",
        "yuanxiangos.ap_startup=smp-sync yuanxiangos.smp_acceptance=1 yuanxiangos.ap_startup_extra=1",
        "other.yuanxiangos.ap_startup=smp-sync yuanxiangos.smp_acceptance=1"
    };
    for (const auto* text : rejected) assert(!requested(text));
    assert(tlb_timeout_mode(nullptr) == TlbTimeoutMode::Disabled);
    assert(tlb_timeout_mode(accepted[0]) == TlbTimeoutMode::Disabled);
    const char* timeout = "yuanxiangos.ap_startup=smp-sync yuanxiangos.smp_acceptance=1 yuanxiangos.smp_tlb_timeout=1";
    assert(requested(timeout));
    assert(tlb_timeout_mode(timeout) == TlbTimeoutMode::Enabled);
    assert(!requested("yuanxiangos.smp_tlb_timeout=1"));
    const char* invalid_timeout[] = {
        "yuanxiangos.ap_startup=smp-sync yuanxiangos.smp_acceptance=1 yuanxiangos.smp_tlb_timeout",
        "yuanxiangos.ap_startup=smp-sync yuanxiangos.smp_acceptance=1 yuanxiangos.smp_tlb_timeout=0",
        "yuanxiangos.ap_startup=smp-sync yuanxiangos.smp_acceptance=1 yuanxiangos.smp_tlb_timeout=01",
        "yuanxiangos.ap_startup=smp-sync yuanxiangos.smp_acceptance=1 yuanxiangos.smp_tlb_timeout=1-invalid",
        "yuanxiangos.ap_startup=smp-sync yuanxiangos.smp_acceptance=1 yuanxiangos.smp_tlb_timeout_extra=1",
        "yuanxiangos.ap_startup=smp-sync yuanxiangos.smp_acceptance=1 yuanxiangos.smp_tlb_timeout=1 yuanxiangos.smp_tlb_timeout=1",
        "yuanxiangos.ap_startup=smp-sync yuanxiangos.smp_acceptance=1 yuanxiangos.smp_tlb_timeout=1 yuanxiangos.smp_tlb_timeout=0"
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
