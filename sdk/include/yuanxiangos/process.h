#ifndef YUANXIANGOS_USER_PROCESS_H
#define YUANXIANGOS_USER_PROCESS_H

#include "syscall.h"
#include "shell_arguments.h"
#include "shell_path.h"

namespace YuanxiangOS::UserABI::Process {

constexpr uint32_t LaunchVersion = 1;
constexpr uint32_t MaxCommands = 32;
constexpr uint32_t CommandCapacity = 32;
constexpr uint32_t Running = 1;
constexpr uint32_t Completed = 2;
constexpr uint32_t Faulted = 3;
constexpr uint32_t Cancelled = 4;
constexpr uint32_t GuiStarted = 5;
constexpr uint32_t Pending = 6;
constexpr uint32_t LaunchFailed = 7;
constexpr int32_t Busy = -16;
constexpr int32_t NotFound = -2;
constexpr int32_t CapacityExceeded = -28;
constexpr int32_t Unsupported = -95;

// Fixed-size wire request. No kernel objects or user pointers are retained.
struct LaunchRequest {
    uint32_t version;
    uint32_t struct_size;
    char command[Shell::CommandLineCapacity + 1];
    char cwd[Shell::PathCapacity];
    uint8_t reserved[3];
};

// Handles identify only the caller's own foreground execution relationship.
// A PID is never accepted as process-control authorization.
struct LaunchInfo {
    uint32_t handle;
    uint32_t state;
    uint32_t exit_status;
    uint32_t fault_vector;
    uint32_t input;
    uint32_t output;
    uint32_t error;
    uint32_t reserved;
};

struct CommandInfo {
    uint32_t app_id;
    uint32_t execution_modes;
    uint32_t max_arguments;
    uint32_t alias_count;
    char command[CommandCapacity];
    char aliases[4][CommandCapacity];
};

static_assert(sizeof(LaunchRequest) == 268, "Launch request wire ABI");
static_assert(sizeof(LaunchInfo) == 32, "Launch result wire ABI");
static_assert(sizeof(CommandInfo) == 176, "Command metadata wire ABI");

inline int32_t submit(const LaunchRequest& request) {
    return invoke(Call::ApplicationSubmit, reinterpret_cast<uintptr_t>(&request), sizeof(request));
}
inline int32_t inspect(uint32_t handle, LaunchInfo& output) {
    return invoke(Call::ApplicationInspect, handle, reinterpret_cast<uintptr_t>(&output), sizeof(output));
}
inline int32_t cancel(uint32_t handle) {
    return invoke(Call::ApplicationCancel, handle);
}
inline int32_t release(uint32_t handle) {
    return invoke(Call::ApplicationRelease, handle);
}
inline int32_t command_at(uint32_t index, CommandInfo& output) {
    return invoke(Call::ApplicationCommandAt, index, reinterpret_cast<uintptr_t>(&output), sizeof(output));
}

}
#endif
