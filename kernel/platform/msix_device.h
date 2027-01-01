#ifndef YUANXIANGOS_PLATFORM_MSIX_DEVICE_H
#define YUANXIANGOS_PLATFORM_MSIX_DEVICE_H

#include "msix_table.h"
#include "msi_irq.h"
#include "pci.h"

namespace YuanxiangOS::Platform::Msi {

// One exclusively owned MSI-X table entry per device. No dynamic BAR
// assignment, shared vectors, MSI fallback or interrupt remapping.
class MsixDevice {
public:
    MsixDevice() = default;
    MsixDevice(const MsixDevice&) = delete;
    MsixDevice& operator=(const MsixDevice&) = delete;

    // Prepare the selected entry and enable PCI MSI-X while retaining
    // the function-wide mask and all per-entry masks.
    // Only an active registered driver may claim its existing BAR resources.
    // Memory decoding and bus mastering must be enabled, and INTx disabled.
    bool prepare(DeviceId owner, uint16_t index, DeviceIrqHandler handler, void* context);
    // Caller must configure its device-specific queue/vector routing before
    // enabling delivery. All other table entries remain masked.
    bool enable();
    // Mask delivery without retiring the vector. Safe from the BSP ISR.
    bool mask_delivery();
    // Caller must suppress device-specific notification generation first.
    // A failed stop permanently quarantines the vector until reboot.
    bool stop();
    bool prepared() const { return prepared_; }
    bool enabled() const { return enabled_; }
    bool quarantined() const { return quarantined_; }
    uint8_t vector() const { return vector_; }
    uint16_t index() const { return index_; }

private:
    bool identity_present() const;
    bool resolve_resources(const DeviceRecord& record);
    bool mask_all_entries();
    bool fail_preparation();
    bool set_function_control(bool enabled, bool masked);
    bool set_entry_mask(bool masked);
    bool pending_clear() const;
    bool quarantine();
    DeviceId owner_ = InvalidDeviceId;
    PCIDevice device_{};
    MsixCapability capability_{};
    volatile MsixTableEntry* table_ = nullptr;
    volatile uint32_t* pending_ = nullptr;
    uint32_t pending_bit_ = 0;
    uint16_t index_ = NoQueueVector;
    uint8_t vector_ = InvalidVector;
    bool prepared_ = false;
    bool enabled_ = false;
    bool quarantined_ = false;
};

}
#endif
