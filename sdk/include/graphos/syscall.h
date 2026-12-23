#ifndef GRAPHOS_USER_SYSCALL_H
#define GRAPHOS_USER_SYSCALL_H

#include <stdint.h>

namespace GraphOS {
namespace UserABI {

#if defined(__x86_64__)
constexpr uint32_t Version = 0x00040000u;
#else
constexpr uint32_t Version = 0x00030000u;
#endif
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
    GetClientInfo = 20,
#if defined(__x86_64__)
    WaitEvent = 21,
    NetworkStatus = 32,
    SocketOpen = 33,
    SocketConnect = 34,
    SocketEvents = 35,
    SocketRead = 36,
    SocketWrite = 37,
    SocketClose = 38,
    SocketWait = 39,
    SocketListen = 40,
    SocketAccept = 41,
    GetRandom = 42,
    SSHGetConfiguration = 43,
    QueryMemory = 44,
    QueryProcesses = 45,
    FileStat = 46,
    FileList = 47,
    FileRead = 48,
    SSHServiceStatus = 49,
    SSHServiceControl = 50,
#endif
};

constexpr int32_t InvalidArgument = -22;
constexpr int32_t BadAddress = -14;
constexpr int32_t PermissionDenied = -13;
constexpr int32_t WouldBlock = -11;
constexpr int32_t NotImplemented = -38;

#if defined(__i386__) || defined(__x86_64__)
// INT 0x80 transport: AX=call, BX/CX/DX/SI/DI=arguments.
// Native x86-64 passes complete 64-bit pointers and arguments.
inline int32_t invoke(Call number, uintptr_t a = 0, uintptr_t b = 0,
                      uintptr_t c = 0, uintptr_t d = 0, uintptr_t e = 0) {
    uintptr_t result = static_cast<uint32_t>(number);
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
    return invoke(Call::WriteLog, reinterpret_cast<uintptr_t>(text), bytes);
}

[[noreturn]] inline void exit(uint32_t status) {
    invoke(Call::Exit, status);
    for (;;) yield();
}
#endif

}
}

#endif
