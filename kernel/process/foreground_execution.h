#ifndef YUANXIANGOS_FOREGROUND_EXECUTION_H
#define YUANXIANGOS_FOREGROUND_EXECUTION_H

#include "../../sdk/include/yuanxiangos/process.h"

namespace YuanxiangOS::Process::Foreground {

namespace ABI = UserABI::Process;

constexpr uint32_t Capacity = 4;

// Requests are copied into kernel-owned bounded storage by the syscall
// handler. All process and GUI mutations occur in trusted main context.
// A relationship is bound to its actual caller PID, never a supplied PID.
int32_t submit(uint32_t owner, const ABI::LaunchRequest& request);
int32_t inspect(uint32_t owner, uint32_t handle, ABI::LaunchInfo& output);
int32_t request_cancel(uint32_t owner, uint32_t handle);
int32_t request_release(uint32_t owner, uint32_t handle);
int32_t command_at(uint32_t owner, uint32_t index, ABI::CommandInfo& output);
void release_owner(uint32_t owner);
void poll();

}
#endif
