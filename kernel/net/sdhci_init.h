#ifndef YUANXIANGOS_SDHCI_INIT_H
#define YUANXIANGOS_SDHCI_INIT_H
#include "sdhci_command.h"

namespace YuanxiangOS::Net::SDHCI {
struct HostControlIO {
    CommandIO registers;
    void (*write8)(void*, uint16_t, uint8_t);
    bool (*delay_ms)(void*, uint32_t);
};

// Requires exclusive ownership of a verified SDIO-only controller.
// Never call on an unidentified storage controller.
bool initialize_host(const HostControlIO& io, uint32_t& voltage_window);
bool initialization_self_test();
}
#endif
