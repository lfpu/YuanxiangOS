#ifndef GRAPHOS_USER_SYSCALL_H
#define GRAPHOS_USER_SYSCALL_H

#include <stdint.h>

namespace GraphOS {
namespace UserABI {

constexpr uint32_t Version = 0x00030000u;
constexpr uint32_t MaxLogBytes = 256;

enum class Call : uint32_t {
    Yield = 0,
    Exit = 1,
    GetAbiVersion = 2,
    GetPid = 3,
    WriteLog = 4,
    GetTicks = 5,
    ReceiveEvent = 16,
    SubmitDrawCommands = 17,
    RequestRedraw = 18,
    SetWindowTitle = 19,
    GetClientInfo = 20
};

constexpr int32_t InvalidArgument = -22;
constexpr int32_t BadAddress = -14;
constexpr int32_t PermissionDenied = -13;
constexpr int32_t WouldBlock = -11;
constexpr int32_t NotImplemented = -38;

#if defined(__i386__)
inline int32_t invoke(Call number, uint32_t a = 0, uint32_t b = 0,
                      uint32_t c = 0, uint32_t d = 0, uint32_t e = 0) {
    uint32_t result = static_cast<uint32_t>(number);
    asm volatile("int $0x80" : "+a"(result)
                 : "b"(a), "c"(b), "d"(c), "S"(d), "D"(e)
                 : "memory", "cc");
    return static_cast<int32_t>(result);
}

inline uint32_t abi_version() {
    return static_cast<uint32_t>(invoke(Call::GetAbiVersion));
}

inline uint32_t pid() {
    return static_cast<uint32_t>(invoke(Call::GetPid));
}

inline uint32_t ticks() {
    return static_cast<uint32_t>(invoke(Call::GetTicks));
}

inline void yield() { invoke(Call::Yield); }

inline int32_t write_log(const char* text, uint32_t bytes) {
    return invoke(Call::WriteLog, reinterpret_cast<uint32_t>(text), bytes);
}

[[noreturn]] inline void exit(uint32_t status) {
    invoke(Call::Exit, status);
    for (;;) yield();
}
#endif

}
}

#endif
