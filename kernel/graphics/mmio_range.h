#ifndef GRAPHOS_GRAPHICS_MMIO_RANGE_H
#define GRAPHOS_GRAPHICS_MMIO_RANGE_H

#include "../platform/mmio_range.h"

// Compatibility interface for existing graphics drivers. The platform
// policy remains unchanged until device-specific resource validation
// is available for every consumer.
namespace GraphOS {
namespace Graphics {
using Platform::supported_mmio_range;
}
}

#endif
