#ifndef YUANXIANGOS_PLATFORM_MSI_PROBE_H
#define YUANXIANGOS_PLATFORM_MSI_PROBE_H

namespace YuanxiangOS::Platform::MsiProbe {
// Isolated QEMU EDU hardware acceptance only.
// Must execute after APIC activation with interrupts enabled.
#if defined(YUANXIANGOS_MSI_PROBE_FIXTURE)
bool run();
#endif
}
#endif
