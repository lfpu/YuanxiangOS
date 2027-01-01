#ifndef YUANXIANGOS_PROCESS_SHELL_WORKER_H
#define YUANXIANGOS_PROCESS_SHELL_WORKER_H

#include <stdint.h>

namespace YuanxiangOS::Process::ShellWorker {

constexpr uint32_t MaxWorkers = 4;

// Serialized kernel main context only. Each frontend owns its worker
// relationship and master endpoint. Workers receive only explicitly
// granted CLI execution authority and never inherit frontend capabilities.
// Pure identity check, shared by launch policy and negative acceptance.
bool verify_image(const void* image, uint32_t bytes);
int32_t start(uint32_t owner);
void poll();

// Statistics for bounded resource and lifecycle acceptance tests.
struct Statistics {
    uint32_t active;
    uint64_t started;
    uint64_t reclaimed;
};
Statistics statistics();

} // namespace YuanxiangOS::Process::ShellWorker
#endif
