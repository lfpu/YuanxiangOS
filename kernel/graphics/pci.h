#ifndef YUANXIANGOS_GRAPHICS_PCI_H
#define YUANXIANGOS_GRAPHICS_PCI_H

#include "../platform/pci.h"

// Compatibility aliases for existing display drivers. The implementation
// belongs to the platform layer and is shared by all PCI consumers.
namespace YuanxiangOS {
namespace Graphics {
using Platform::PCIDevice;
using Platform::PCI;
}
}

#endif
