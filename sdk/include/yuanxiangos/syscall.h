#ifndef YUANXIANGOS_USER_SYSCALL_H
#define YUANXIANGOS_USER_SYSCALL_H

#include <stdint.h>
#if !defined(__x86_64__)
#error YuanxiangOS user ABI requires native AMD64
#endif
static_assert(sizeof(uintptr_t) == 8, "YuanxiangOS requires 64-bit user pointers");

namespace YuanxiangOS {
namespace UserABI {

constexpr uint32_t Version = 0x00040000u;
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
    ServiceEnumerate = 51,
    ServiceInspect = 52,
    ServiceControl = 53,
    FileDescriptorOpen = 54,
    FileDescriptorRead = 55,
    FileDescriptorSeek = 56,
    FileDescriptorClose = 57,
    TtyRead = 58,
    TtyWrite = 59,
    TtyInspect = 60,
    TtyResize = 61,
    TtyClose = 62,
    TtyWait = 63,
    ShellWorkerOpen = 64,
    SleepTicks = 65,
    SocketFinish = 66,
    SocketPeer = 67,
    WebGetConfiguration = 68,
    WebObserveTime = 69,
    LogQuery = 70,
    StandardRead = 71,
    StandardWrite = 72,
    StandardWait = 73,
    StandardClose = 74,
    ApplicationSubmit = 75,
    ApplicationInspect = 76,
    ApplicationCancel = 77,
    ApplicationRelease = 78,
    ApplicationCommandAt = 79,
};

constexpr int32_t InvalidArgument = -22;
constexpr int32_t BadAddress = -14;
constexpr int32_t PermissionDenied = -13;
constexpr int32_t WouldBlock = -11;
constexpr int32_t NotImplemented = -38;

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

// Relative monotonic-clock delay. Zero succeeds immediately.
// Positive delays block without consuming user CPU time.
// Bound the interval to half the 32-bit tick counter range.
constexpr uint32_t MaxSleepTicks = 0x7fffffffu;
inline int32_t sleep_ticks(uint32_t duration) {
    return invoke(Call::SleepTicks, duration);
}

inline int32_t write_log(const char* text, uint32_t bytes) {
    return invoke(Call::WriteLog, reinterpret_cast<uintptr_t>(text), bytes);
}

[[noreturn]] inline void exit(uint32_t status) {
    invoke(Call::Exit, status);
    for (;;) yield();
}

}
} // namespace YuanxiangOS

#endif
