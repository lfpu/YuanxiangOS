#ifndef GRAPHOS_SYSTEM_RUNTIME_H
#define GRAPHOS_SYSTEM_RUNTIME_H

namespace GraphOS::Runtime {

// Optional presentation consumer. Core scheduling and networking do not
// require a desktop, window manager, framebuffer or application registry.
using PresentationStep = void (*)();

// Invoked from kernel main context after core initialization and IRQ setup.
[[noreturn]] void run(PresentationStep presentation = nullptr);

}

#endif
