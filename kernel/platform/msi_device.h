#ifndef YUANXIANGOS_PLATFORM_MSI_DEVICE_H
#define YUANXIANGOS_PLATFORM_MSI_DEVICE_H

#include "pci_msi_capability.h"
#include "msi_irq.h"
#include "pci.h"

namespace YuanxiangOS::Platform::Msi {

// Conventional PCI MSI, one message per exclusively owned endpoint.
// The driver must suppress and acknowledge its own interrupt sources
// before preparation and before stopping. No implicit INTx fallback.
// Preparation requires memory decoding and bus mastering enabled, with
// legacy INTx disabled. The caller owns DMA and bus-master teardown.
class MsiDevice {
public:
    MsiDevice() = default;
    MsiDevice(const MsiDevice&) = delete;
    MsiDevice& operator=(const MsiDevice&) = delete;

    bool prepare(DeviceId owner, DeviceIrqHandler handler, void* context);
    bool enable();
    bool mask_delivery();
    bool stop();
    bool prepared() const { return prepared_; }
    bool enabled() const { return enabled_; }
    bool quarantined() const { return quarantined_; }
    uint8_t vector() const { return vector_; }

private:
    bool identity_present() const;
    bool set_control(bool enabled);
    bool mask_messages(bool masked);
    bool pending_clear() const;
    bool fail_preparation();
    bool quarantine();

    DeviceId owner_ = InvalidDeviceId;
    PCIDevice device_{};
    Capability capability_{};
    uint8_t vector_ = InvalidVector;
    bool prepared_ = false;
    bool enabled_ = false;
    bool quarantined_ = false;
};

}
#endif
