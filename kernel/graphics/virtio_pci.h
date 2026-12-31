#ifndef GRAPHOS_VIRTIO_PCI_H
#define GRAPHOS_VIRTIO_PCI_H

#include "pci.h"
#include "../drivers/virtio/virtio_pci.h"

// Preserve existing graphics source compatibility while moving shared
// transport implementation into the device driver infrastructure.
namespace GraphOS {
namespace Graphics {
using Virtio::VirtioCommonConfig;
using Virtio::VirtioPCITransport;
using Virtio::VirtioPCI;
}
}

#endif
