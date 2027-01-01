#ifndef YUANXIANGOS_SDHCI_MMIO_H
#define YUANXIANGOS_SDHCI_MMIO_H
#include "sdhci_init.h"

namespace YuanxiangOS::Net::SDHCI {

// MMIO adapter for an explicitly identified and exclusively owned SDIO host.
// Preparing this adapter does not reset, power on or write to the controller.
struct MmioContext {
    uintptr_t base;
};

bool prepare_mmio(MmioContext& context, uint64_t base, uint64_t length, HostControlIO& output);
bool mmio_self_test();

}
#endif
