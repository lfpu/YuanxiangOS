#ifndef YUANXIANGOS_PROCESS_SMP_RESTRICTED_DISPATCH64_H
#define YUANXIANGOS_PROCESS_SMP_RESTRICTED_DISPATCH64_H

#if !defined(YUANXIANGOS_SMP_FIXTURE) || !defined(__x86_64__)
#error Restricted AP Manager execution requires an isolated AMD64 acceptance image
#endif

#include <stdint.h>
#include "../arch/x86/interrupt_frame64.h"
#include "../arch/x86/scheduler_return64.h"
#include "../platform/cpu_private_resources.h"
#include "../platform/cpu_runtime_table.h"

namespace YuanxiangOS::Process::RestrictedDispatch64 {

// Separate acceptance authority. Does not authorize ordinary Manager APIs
// on an AP, nor permit arbitrary ELF images or shared service syscalls.
// BSP preparation and final reclamation require globally quiescent tasks.
constexpr uint32_t Rounds = 32;
constexpr uint32_t PollLimit = 100000000u;

bool prepare(const Platform::CpuRuntime::Table& table, uintptr_t directory) noexcept;
// BSP only, after the platform work gate confirms all CPU arrivals.
// The confirmation mask must originate from actual AP readiness publication.
bool authorize_arrived(uint32_t confirmed_mask) noexcept;
bool execute(uint32_t logical_id, X86::SchedulerReturn64::StackRange scheduler_stack,
             Platform::CpuRuntime::PrivateResources& resource) noexcept;
// BSP-only registry acceptance while an AP owns a real user task.
bool exercise_registry_concurrent() noexcept;
bool active(uint32_t logical_id) noexcept;
uintptr_t dispatch(uint32_t logical_id, const X86::InterruptFrame64* frame) noexcept;
// BSP only, after the platform has observed completion from every worker.
bool revoke_completed(uint32_t confirmed_mask) noexcept;
bool verify_and_reclaim(uint32_t count) noexcept;
uint32_t checkpoint() noexcept;

}
#endif
