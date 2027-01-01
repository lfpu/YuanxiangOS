#ifndef YUANXIANGOS_DRIVERS_VIRTIO_PCI_H
#define YUANXIANGOS_DRIVERS_VIRTIO_PCI_H
#include <stdint.h>
#include "../../platform/pci.h"
#if defined(__x86_64__)
#include "../../platform/device_registry.h"
#endif

namespace YuanxiangOS {
namespace Virtio {
using Platform::PCIDevice;

struct __attribute__((packed)) VirtioCommonConfig {
    uint32_t device_feature_select;
    uint32_t device_feature;
    uint32_t driver_feature_select;
    uint32_t driver_feature;
    uint16_t msix_config;
    uint16_t num_queues;
    uint8_t device_status;
    uint8_t config_generation;
    uint16_t queue_select;
    uint16_t queue_size;
    uint16_t queue_msix_vector;
    uint16_t queue_enable;
    uint16_t queue_notify_off;
    uint64_t queue_desc;
    uint64_t queue_driver;
    uint64_t queue_device;
};

static_assert(sizeof(VirtioCommonConfig)==56,"VirtIO PCI common configuration layout");

struct VirtioPCITransport {
    volatile VirtioCommonConfig* common;
    uintptr_t notify_base;
    uint32_t notify_length;
    uint32_t notify_multiplier;
    volatile uint8_t* isr;
    volatile uint8_t* device_config;
    uint32_t device_config_length;
    uint16_t original_command;
#if defined(__x86_64__)
    Platform::DeviceId registry_id;
    Platform::DriverKind registry_driver;
#endif
};

class VirtioPCI {
public:
    static bool discover(const PCIDevice& device,VirtioPCITransport& transport,uint16_t device_id=0x1050);
    static bool negotiate(VirtioPCITransport& transport,uint16_t minimum_queues=2,uint32_t required_device_features=0,uint32_t optional_device_features=0,uint32_t* negotiated_features=nullptr);
    static bool reset(VirtioPCITransport& transport);
    // Publish lifecycle changes only after the owning driver confirms them.
    static bool activate_binding(VirtioPCITransport& transport);
    static void release_binding(VirtioPCITransport& transport,bool quiesced,bool failed);
    static bool notify(VirtioPCITransport& transport,uint16_t queue,uint16_t offset);
};

}
}
#endif
