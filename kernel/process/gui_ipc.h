#ifndef YUANXIANGOS_KERNEL_GUI_IPC_H
#define YUANXIANGOS_KERNEL_GUI_IPC_H

#include "../idt.h"
#include "../apps/application.h"
#include "../apps/app_event.h"
#include "../apps/app_services.h"
#include "../memory/virtual_memory.h"
#include "../../sdk/include/yuanxiangos/gui_ipc.h"

namespace YuanxiangOS {
namespace Process {

class GuiIPC {
public:
    // All ownership bindings are established by trusted kernel code.
    static bool attach(uint32_t pid, const ApplicationContext& context);
    static bool detach(uint32_t pid);
    // Verify the kernel-established application identity of a local GUI process.
    static bool owns_application(uint32_t pid, AppId app_id);
    static bool enqueue(uint32_t pid, const AppEvent& event);
    static bool update_client(uint32_t pid, const WindowInfo& info);
    static bool request_frame(uint32_t pid);

#if defined(__x86_64__)
    // Serialized AMD64 channel identity. Independent of resize generation.
    // Zero means no channel is attached to this process.
    static uint64_t wait_generation(uint32_t pid);
    // Internal readiness: positive means ready, zero means not ready,
    // negative means the registered channel identity is no longer valid.
    static int32_t wait_ready(uint32_t pid,uint64_t generation);
#endif

    // Replay only a fully validated, committed command buffer in GUI context.
    // Rendering is performed by the existing clipped AppServices interface.
    static void replay(uint32_t pid, const ApplicationContext& context);

    // Called from INT 0x80 with interrupts disabled.
    // No GUI callbacks or drawing operations execute in the interrupt handler.
    static int32_t syscall(uint32_t pid, const Memory::AddressSpace& space,
                           const Registers& regs);

    // Apply deferred redraw requests in the desktop main context.
    static void flush_pending();
    static bool self_test();
};

}
}

#endif
