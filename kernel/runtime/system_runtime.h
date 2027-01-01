#ifndef YUANXIANGOS_SYSTEM_RUNTIME_H
#define YUANXIANGOS_SYSTEM_RUNTIME_H

namespace YuanxiangOS::Runtime {

// Optional presentation consumer. Core scheduling and networking do not
// require a desktop, window manager, framebuffer or application registry.
using PresentationStep = void (*)();

#if defined(__x86_64__)
// Read-only BSP idle accounting for optional presentation consumers.
// This is not hardware power consumption or whole-machine CPU utilization.
struct PresentationLoad {
    unsigned long long elapsed_ns;
    unsigned long long idle_ns;
    unsigned long long invalid_samples;
    bool valid;
};
PresentationLoad presentation_load();
#endif

// Invoked from kernel main context after core initialization and IRQ setup.
[[noreturn]] void run(PresentationStep presentation = nullptr);

}

#endif
