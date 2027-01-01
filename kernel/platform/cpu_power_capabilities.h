#ifndef YUANXIANGOS_PLATFORM_CPU_POWER_CAPABILITIES_H
#define YUANXIANGOS_PLATFORM_CPU_POWER_CAPABILITIES_H

#include <stdint.h>

namespace YuanxiangOS::Platform::CpuPower {

struct Registers { uint32_t a=0,b=0,c=0,d=0; };
enum class Vendor : uint8_t { Unknown, Intel, Amd };
struct Capabilities {
    Vendor vendor=Vendor::Unknown;
    bool hypervisor=false;
    bool msr=false;
    bool monitor=false;
    bool mwait_extensions=false;
    bool mwait_interrupt_break=false;
    uint8_t idle_substates[8]{};
    bool digital_thermal_sensor=false;
    bool package_thermal_sensor=false;
    bool enhanced_speedstep=false;
    bool turbo=false;
    bool hardware_pstates=false;
    bool aperf_mperf=false;
    bool amd_temperature_sensor=false;
    bool amd_hardware_pstates=false;
    bool amd_core_performance_boost=false;
    bool amd_cppc=false;
};

// CPUID advertisement only. No instruction, MSR or firmware power-control
// authorization is implied, including when running under a hypervisor.
template<class Read>
Capabilities discover(Read read) noexcept {
    Capabilities out{};
    const auto root=read(0u,0u);
    if (root.b==0x756e6547u && root.d==0x49656e69u && root.c==0x6c65746eu)
        out.vendor=Vendor::Intel;
    else if (root.b==0x68747541u && root.d==0x69746e65u && root.c==0x444d4163u)
        out.vendor=Vendor::Amd;
    if (root.a<1u) return out;
    const auto basic=read(1u,0u);
    out.hypervisor=(basic.c&(1u<<31))!=0;
    out.msr=(basic.d&(1u<<5))!=0;
    out.monitor=(basic.c&(1u<<3))!=0;
    if (out.vendor==Vendor::Intel) {
        out.enhanced_speedstep=(basic.c&(1u<<7))!=0;
        if (out.monitor && root.a>=5u) {
            const auto idle=read(5u,0u);
            out.mwait_extensions=(idle.c&1u)!=0;
            out.mwait_interrupt_break=out.mwait_extensions && (idle.c&2u)!=0;
            if (out.mwait_extensions)
                for (unsigned i=0;i<8;++i) out.idle_substates[i]=uint8_t((idle.d>>(4u*i))&15u);
        }
        if (root.a>=6u) {
            const auto thermal=read(6u,0u);
            out.digital_thermal_sensor=(thermal.a&1u)!=0;
            out.turbo=(thermal.a&(1u<<1))!=0;
            out.package_thermal_sensor=(thermal.a&(1u<<6))!=0;
            out.hardware_pstates=(thermal.a&(1u<<7))!=0;
            out.aperf_mperf=(thermal.c&1u)!=0;
        }
    } else if (out.vendor==Vendor::Amd) {
        const auto extended=read(0x80000000u,0u);
        if (extended.a>=0x80000007u && extended.a<=0x8fffffffu) {
            const auto power=read(0x80000007u,0u);
            out.amd_temperature_sensor=(power.d&1u)!=0;
            out.amd_hardware_pstates=(power.d&(1u<<7))!=0;
            out.amd_core_performance_boost=(power.d&(1u<<9))!=0;
        }
        if (extended.a>=0x80000008u && extended.a<=0x8fffffffu) {
            const auto performance=read(0x80000008u,0u);
            out.amd_cppc=(performance.b&(1u<<27))!=0;
        }
    }
    return out;
}

// Deliberately retain the verified HLT and periodic-clock backend. These
// capabilities do not establish AML evaluation, per-CPU coordination,
// safe register access, temperature conversion or calibrated energy units.
struct Policy {
    bool hlt=true;
    bool periodic_clock=true;
    bool mwait=false;
    bool performance_control=false;
    bool thermal_register_access=false;
    bool energy_register_access=false;
};
constexpr Policy conservative_policy(const Capabilities&) noexcept { return {}; }

}
#endif
