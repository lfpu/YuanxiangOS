#ifndef YUANXIANGOS_NET_SDHCI_H
#define YUANXIANGOS_NET_SDHCI_H

#include <stdint.h>

namespace YuanxiangOS::Net::SDHCI {

// Read-only discovery of standard PCI SD host controllers.
// A discovered host is not evidence of an attached or supported SDIO card.
struct HostInfo {
    uint8_t bus, slot, function;
    uint16_t vendor, device;
    uintptr_t registers;
    uint16_t version;
    uint32_t capabilities;
    uint32_t present_state;
};

bool discover(HostInfo& host);

}
#endif
