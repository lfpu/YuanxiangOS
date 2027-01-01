#ifndef YUANXIANGOS_TERMINAL_SERVICE_ABI_TEST_H
#define YUANXIANGOS_TERMINAL_SERVICE_ABI_TEST_H

#include <yuanxiangos/service.h>

#if defined(__x86_64__)
namespace YuanxiangOS::TerminalTest {
namespace U = UserABI;
namespace S = UserABI::Service;

// Non-destructive diagnostics executed by the trusted local Terminal.
// All control requests below are deliberately invalid and must be rejected.
inline bool service_abi_test() {
    S::Entry entry{};
    S::Status before{}, after{};
    if (S::enumerate(0, entry) != 1 || entry.version != S::InterfaceVersion || entry.id != S::SSH)
        return false;
    if (S::inspect(S::SSH, before) != 0 || before.version != S::InterfaceVersion)
        return false;
    const uintptr_t ep = reinterpret_cast<uintptr_t>(&entry);
    const uintptr_t sp = reinterpret_cast<uintptr_t>(&after);
    constexpr uintptr_t HighId = 0x100000001ULL;
    constexpr uintptr_t UnknownId = 0xffffffffu;
    constexpr auto E = U::Call::ServiceEnumerate;
    constexpr auto I = U::Call::ServiceInspect;
    constexpr auto C = U::Call::ServiceControl;

    if (U::invoke(E, HighId, ep, sizeof(entry)) != U::InvalidArgument) return false;
    if (U::invoke(E, 0, ep, sizeof(entry) - 1u) != U::InvalidArgument) return false;
    if (U::invoke(E, 0, ep, sizeof(entry) + 1u) != U::InvalidArgument) return false;
    if (U::invoke(E, 0, ep, sizeof(entry), 1u) != U::InvalidArgument) return false;
    if (U::invoke(E, 0, ep, sizeof(entry), 0u, 1u) != U::InvalidArgument) return false;
    if (U::invoke(E, 0, 0, sizeof(entry)) != U::BadAddress) return false;
    if (U::invoke(E, S::Capacity, ep, sizeof(entry)) != 0) return false;

    if (U::invoke(I, 0, sp, sizeof(after)) != U::InvalidArgument) return false;
    if (U::invoke(I, HighId, sp, sizeof(after)) != U::InvalidArgument) return false;
    if (U::invoke(I, S::SSH, sp, sizeof(after) - 1u) != U::InvalidArgument) return false;
    if (U::invoke(I, S::SSH, sp, sizeof(after) + 1u) != U::InvalidArgument) return false;
    if (U::invoke(I, S::SSH, sp, sizeof(after), 1u) != U::InvalidArgument) return false;
    if (U::invoke(I, S::SSH, sp, sizeof(after), 0u, 1u) != U::InvalidArgument) return false;
    if (U::invoke(I, UnknownId, sp, sizeof(after)) != S::NotFound) return false;
    if (U::invoke(I, S::SSH, 0, sizeof(after)) != U::BadAddress) return false;
    if (U::invoke(I, S::SSH, 0x100000u, sizeof(after)) != U::BadAddress) return false;
    if (U::invoke(I, S::SSH, UINTPTR_MAX - 7u, sizeof(after)) != U::BadAddress) return false;
    const uintptr_t code = reinterpret_cast<uintptr_t>(&service_abi_test);
    if (U::invoke(I, S::SSH, code, sizeof(after)) != U::BadAddress) return false;

    if (U::invoke(C, 0, 1u) != U::InvalidArgument) return false;
    if (U::invoke(C, HighId, 1u) != U::InvalidArgument) return false;
    if (U::invoke(C, UnknownId, 1u) != U::InvalidArgument) return false;
    if (U::invoke(C, S::SSH, 2u) != U::InvalidArgument) return false;
    if (U::invoke(C, S::SSH, HighId) != U::InvalidArgument) return false;
    if (U::invoke(C, S::SSH, 0u, 1u) != U::InvalidArgument) return false;
    if (U::invoke(C, S::SSH, 0u, 0u, 1u) != U::InvalidArgument) return false;
    if (U::invoke(C, S::SSH, 0u, 0u, 0u, 1u) != U::InvalidArgument) return false;

    if (S::inspect(S::SSH, after) != 0) return false;
    return before.configured == after.configured && before.enabled == after.enabled &&
           before.pid == after.pid && before.state == after.state;
}
}
#endif
#endif
