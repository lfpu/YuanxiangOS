#ifndef YUANXIANGOS_BOOT_PRESENTATION_CHECKPOINT_H
#define YUANXIANGOS_BOOT_PRESENTATION_CHECKPOINT_H

// Optional boot-only observation hook. No dependency on graphics, memory,
// scheduling, interrupt handling or application interfaces.
namespace YuanxiangOS::BootPresentation {

using CheckpointCallback = void (*)(void*, const char*);
inline CheckpointCallback checkpoint_callback = nullptr;
inline void* checkpoint_context = nullptr;

inline void attach_checkpoint(CheckpointCallback callback, void* context) {
    checkpoint_context = context;
    checkpoint_callback = callback;
}

inline void detach_checkpoint() {
    checkpoint_callback = nullptr;
    checkpoint_context = nullptr;
}

// Invoke exclusively at existing BSP boot-test boundaries, after ordinary
// synchronous operations have returned and no resource lease is held.
inline void checkpoint(const char* observed_status = nullptr) {
    if (checkpoint_callback) checkpoint_callback(checkpoint_context, observed_status);
}

}
#endif
