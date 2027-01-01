#include "../../kernel/platform/cpu_power_capabilities.h"
#include <cassert>
#include <cstdio>

using namespace YuanxiangOS::Platform::CpuPower;

static void verify_policy(const Capabilities& caps) {
    const auto policy=conservative_policy(caps);
    assert(policy.hlt && policy.periodic_clock);
    assert(!policy.mwait && !policy.performance_control);
    assert(!policy.thermal_register_access && !policy.energy_register_access);
}

int main() {
    const auto intel=discover([](uint32_t leaf,uint32_t subleaf)->Registers {
        assert(subleaf==0);
        switch (leaf) {
        case 0: return {6,0x756e6547u,0x6c65746eu,0x49656e69u};
        case 1: return {0,0,(1u<<3)|(1u<<7)|(1u<<31),1u<<5};
        case 5: return {64,64,3,0x00003210u};
        case 6: return {0xc3u,0,1,0};
        default: assert(false); return {};
        }
    });
    assert(intel.vendor==Vendor::Intel && intel.hypervisor && intel.msr);
    assert(intel.monitor && intel.mwait_extensions && intel.mwait_interrupt_break);
    assert(intel.idle_substates[0]==0 && intel.idle_substates[1]==1);
    assert(intel.idle_substates[2]==2 && intel.idle_substates[3]==3);
    assert(intel.digital_thermal_sensor && intel.package_thermal_sensor);
    assert(intel.enhanced_speedstep && intel.turbo && intel.hardware_pstates && intel.aperf_mperf);
    verify_policy(intel);
    std::puts("[PASS] Intel CPUID advertisement does not authorize power control");

    const auto amd=discover([](uint32_t leaf,uint32_t)->Registers {
        switch (leaf) {
        case 0: return {6,0x68747541u,0x444d4163u,0x69746e65u};
        case 1: return {0,0,0,1u<<5};
        case 0x80000000u: return {0x80000008u,0,0,0};
        case 0x80000007u: return {0,0,0,(1u<<0)|(1u<<7)|(1u<<9)};
        case 0x80000008u: return {0,1u<<27,0,0};
        default: assert(false); return {};
        }
    });
    assert(amd.vendor==Vendor::Amd && amd.amd_temperature_sensor);
    assert(amd.amd_hardware_pstates && amd.amd_core_performance_boost && amd.amd_cppc);
    assert(!amd.digital_thermal_sensor && !amd.hardware_pstates);
    verify_policy(amd);
    std::puts("[PASS] AMD feature advertisement does not authorize register access");

    const auto limited=discover([](uint32_t leaf,uint32_t)->Registers {
        if (leaf==0) return {1,0x756e6547u,0x6c65746eu,0x49656e69u};
        assert(leaf==1);
        return {0,0,1u<<3,0};
    });
    assert(limited.monitor && !limited.mwait_extensions && !limited.hardware_pstates);
    verify_policy(limited);
    const auto unknown=discover([](uint32_t leaf,uint32_t)->Registers {
        assert(leaf==0);
        return {};
    });
    assert(unknown.vendor==Vendor::Unknown && !unknown.monitor && !unknown.msr);
    verify_policy(unknown);
    std::puts("Missing leaves and unknown vendor PASS");
    const auto no_monitor=discover([](uint32_t leaf,uint32_t)->Registers {
        if (leaf==0) return {6,0x756e6547u,0x6c65746eu,0x49656e69u};
        assert(leaf==1 || leaf==6);
        return {};
    });
    assert(!no_monitor.monitor && !no_monitor.mwait_extensions);
    verify_policy(no_monitor);
    std::puts("Unsupported MONITOR leaf PASS");
    std::puts("[PASS] CPU power capability policy 4/4");
}
