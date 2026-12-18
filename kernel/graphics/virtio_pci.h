#ifndef GRAPHOS_VIRTIO_PCI_H
#define GRAPHOS_VIRTIO_PCI_H
#include <stdint.h>
#include "pci.h"

namespace GraphOS {
namespace Graphics {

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
};

class VirtioPCI {
public:
    static bool discover(const PCIDevice& device,VirtioPCITransport& transport);
    static bool negotiate(VirtioPCITransport& transport);
    static bool reset(VirtioPCITransport& transport);
    static bool notify(VirtioPCITransport& transport,uint16_t queue,uint16_t offset);
};

}
}
#endif
