#ifndef YUANXIANGOS_USER_STARTUP_H
#define YUANXIANGOS_USER_STARTUP_H

#include <stdint.h>
#include <stddef.h>

namespace YuanxiangOS::UserABI {

constexpr uint32_t StartupMagic = 0x54524153u;
constexpr uint32_t StartupVersion = 1;
constexpr uint32_t StartupMaxArguments = 33; // argv[0] plus 32 manifest arguments
constexpr uint32_t StartupMaxEnvironment = 16;
constexpr uint32_t StartupStringCapacity = 256;
constexpr uint32_t StartupPathCapacity = 128;
constexpr uint32_t StartupMaxBytes = 4096;

// Addresses are private AMD64 userspace virtual addresses, never kernel pointers.
// Context handles are informational references; kernel ownership checks remain mandatory.
struct StartupContext {
    uint32_t magic;
    uint32_t version;
    uint32_t struct_size;
    uint32_t total_bytes;
    uint32_t app_id;
    uint32_t execution_mode;
    uint32_t argc;
    uint32_t envc;
    uint64_t argv;
    uint64_t envp;
    uint64_t cwd;
    uint64_t context_handle;
    uint32_t stdin_handle;
    uint32_t stdout_handle;
    uint32_t stderr_handle;
    uint32_t reserved;
};

static_assert(sizeof(StartupContext) == 80, "Startup context ABI layout");
static_assert(offsetof(StartupContext, argv) == 32, "Startup argv offset");
static_assert(offsetof(StartupContext, context_handle) == 56, "Startup handle offset");

}
#endif
