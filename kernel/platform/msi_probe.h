#ifndef GRAPHOS_PLATFORM_MSI_PROBE_H
#define GRAPHOS_PLATFORM_MSI_PROBE_H

namespace GraphOS::Platform::MsiProbe {
// Isolated QEMU EDU hardware acceptance only.
// Must execute after APIC activation with interrupts enabled.
#if defined(GRAPHOS_MSI_PROBE_FIXTURE)
bool run();
#endif
}
#endif
