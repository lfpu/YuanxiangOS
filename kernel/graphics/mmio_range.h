#ifndef YUANXIANGOS_GRAPHICS_MMIO_RANGE_H
#define YUANXIANGOS_GRAPHICS_MMIO_RANGE_H

#include "../platform/mmio_range.h"

// Compatibility interface for existing graphics drivers. The platform
// policy remains unchanged until device-specific resource validation
// is available for every consumer.
namespace YuanxiangOS {
namespace Graphics {
using Platform::supported_mmio_range;
}
}

#endif
