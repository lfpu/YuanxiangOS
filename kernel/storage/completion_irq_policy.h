#ifndef YUANXIANGOS_STORAGE_COMPLETION_IRQ_POLICY_H
#define YUANXIANGOS_STORAGE_COMPLETION_IRQ_POLICY_H

#include <stdint.h>

namespace YuanxiangOS::Storage::CompletionIrq {

// IRQ notification is advisory. Only the BSP main context may consume a
// used descriptor, publish terminal completion or retire DMA ownership.
// Serialize every operation with local interrupts excluded.
class Hint {
public:
    bool arm(uint64_t generation) noexcept {
        if (!generation || active_ || fault_) return false;
        generation_=generation;
        pending_=false;
        active_=true;
        return true;
    }

    bool notify() noexcept {
        if (!active_ || fault_ || pending_) return false;
        pending_=true;
        return true;
    }

    bool pending(uint64_t generation) const noexcept {
        return active_ && !fault_ && pending_ && generation==generation_;
    }

    bool retire(uint64_t generation) noexcept {
        if (!active_ || generation!=generation_) return false;
        active_=false;
        pending_=false;
        generation_=0;
        return true;
    }

    void quarantine() noexcept {
        fault_=true;
        pending_=false;
    }

    bool active() const noexcept { return active_; }
    bool fault() const noexcept { return fault_; }

private:
    uint64_t generation_=0;
    bool active_=false;
    bool pending_=false;
    bool fault_=false;
};

// A missing or stale interrupt cannot make an outstanding request invisible.
// Preserve the independently bounded polling and timeout paths.
constexpr uint64_t wake_delay(bool outstanding,bool pending,bool fault,
                              bool clock_valid,uint32_t elapsed_ms,
                              uint32_t polls) noexcept {
    if (!outstanding) return UINT64_MAX;
    if (pending || fault || !clock_valid || elapsed_ms>=1000u ||
        polls>=39999999u) return 0;
    const uint64_t timeout=uint64_t(999u-elapsed_ms)*1000000ULL;
    return timeout<10000000ULL ? timeout : 10000000ULL;
}

// Confirmation of both IRQ teardown and DMA quiescence is required before
// the production driver may release any memory reachable by the old source.
constexpr bool release_allowed(bool irq_quiesced,bool dma_quiesced) noexcept {
    return irq_quiesced && dma_quiesced;
}

}
#endif
