#include "../../kernel/platform/apic_redirection.h"
#include <cassert>
#include <cstdio>

using namespace YuanxiangOS::Platform;

int main() {
    constexpr uint32_t Bsp=7;
    const ApicRedirection expected{0x20u,Bsp<<24};
    assert(verify_bsp_redirection(expected,expected,Bsp));
    assert(verify_bsp_redirection(expected,{0x20u|(1u<<12)|(1u<<14),Bsp<<24},Bsp));
    assert(!verify_bsp_redirection(expected,{0x20u,8u<<24},Bsp));
    assert(!verify_bsp_redirection(expected,{0x20u,255u<<24},Bsp));
    assert(!verify_bsp_redirection(expected,expected,255));
    assert(!verify_bsp_redirection(expected,expected,256));
    assert(!verify_bsp_redirection(expected,expected,8));
    assert(!verify_bsp_redirection(expected,{UINT32_MAX,Bsp<<24},Bsp));
    assert(!verify_bsp_redirection(expected,{0x20u,UINT32_MAX},Bsp));
    std::puts("[PASS] Hardware readback and BSP destination validation");
    const uint32_t changed_bits[]={0,8,9,10,11,13,15,16};
    for (uint32_t bit:changed_bits) {
        ApicRedirection changed=expected;
        changed.low^=1u<<bit;
        assert(!verify_bsp_redirection(expected,changed,Bsp));
    }
    const ApicRedirection logical{0x20u|(1u<<11),Bsp<<24};
    const ApicRedirection lowest{0x20u|(1u<<8),Bsp<<24};
    assert(!verify_bsp_redirection(logical,logical,Bsp));
    assert(!verify_bsp_redirection(lowest,lowest,Bsp));
    const ApicRedirection masked{0x2cu|ApicRedirectionMask|ApicRedirectionPolarity|ApicRedirectionTrigger,Bsp<<24};
    assert(verify_bsp_redirection(masked,masked,Bsp));
    std::puts("[PASS] Delivery mode, vector, polarity, trigger and mask validation");
    std::puts("[PASS] IRQ affinity readback acceptance 2/2");
    return 0;
}
