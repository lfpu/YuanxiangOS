#include "../../kernel/process/foreground_execution.h"
#include "../../kernel/process/process.h"
#include "../../kernel/process/capabilities.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>

using namespace YuanxiangOS::Process;
namespace U = YuanxiangOS::UserABI;
namespace A = U::Process;
namespace F = YuanxiangOS::Process::Foreground;

// Link the real Foreground implementation. Only capability provisioning
// is simulated; lookup, request copying, handles and quotas are production code.
bool Manager::has_capabilities(uint32_t pid, uint32_t required) {
    uint32_t granted = Capability::None;
    if (pid == 101) granted = Capability::ApplicationLaunch;
    if (pid == 102) granted = Capability::CliApplicationLaunch;
    return Capability::permits(granted, required);
}

static A::LaunchRequest request(const char* command) {
    A::LaunchRequest value{};
    value.version = A::LaunchVersion;
    value.struct_size = sizeof(value);
    std::strcpy(value.command, command);
    std::strcpy(value.cwd, "/");
    return value;
}

int main() {
    auto foreground = request("dual-probe");
    auto background = request("stdio-probe J &");
    A::LaunchInfo info{};
    assert(F::submit(0, foreground) == U::PermissionDenied);
    assert(F::submit(103, foreground) == U::PermissionDenied);
    auto malformed = foreground;
    malformed.reserved[0] = 1;
    assert(F::submit(101, malformed) == U::InvalidArgument);
    malformed = foreground;
    malformed.version++;
    assert(F::submit(101, malformed) == U::InvalidArgument);
    malformed = foreground;
    malformed.struct_size--;
    assert(F::submit(101, malformed) == U::InvalidArgument);
    std::puts("PASS: unauthorized and malformed execution requests rejected");

    const int32_t first = F::submit(101, foreground);
    const int32_t second = F::submit(102, foreground);
    assert(first > 0 && second > first);
    assert(F::inspect(101, first, info) == 0 && info.state == A::Pending);
    assert(F::inspect(102, second, info) == 0 && info.handle == static_cast<uint32_t>(second));
    for (uint32_t owner : {101u, 102u}) {
        const uint32_t foreign = owner == 101 ? second : first;
        std::memset(&info, 0xff, sizeof(info));
        assert(F::inspect(owner, foreign, info) == A::NotFound);
        assert(!info.handle && !info.state && !info.input && !info.output && !info.error);
        assert(F::request_cancel(owner, foreign) == A::NotFound);
        assert(F::request_release(owner, foreign) == A::NotFound);
    }
    assert(F::inspect(103, first, info) == U::PermissionDenied);
    assert(F::request_cancel(103, first) == U::PermissionDenied);
    assert(F::request_release(103, first) == U::PermissionDenied);
    assert(F::inspect(101, first, info) == 0 && info.state == A::Pending);
    assert(F::inspect(102, second, info) == 0 && info.state == A::Pending);
    std::puts("PASS: two live authorized owners cannot inspect, cancel or release foreign handles");

    assert(F::inspect(101, 0x7fffffffu, info) == A::NotFound);
    assert(F::request_cancel(101, 0x7fffffffu) == A::NotFound);
    assert(F::request_release(101, 0x7fffffffu) == A::NotFound);
    assert(F::submit(101, foreground) == A::Busy);
    const int32_t job1 = F::submit(101, background);
    const int32_t job2 = F::submit(101, background);
    assert(job1 > second && job2 > job1);
    assert(F::submit(101, background) == A::CapacityExceeded);
    assert(F::submit(102, background) == A::CapacityExceeded);
    assert(F::request_cancel(101, job1) == 0);
    assert(F::request_release(102, second) == 0);
    assert(F::inspect(101, job2, info) == 0);
    assert(F::inspect(102, job2, info) == A::NotFound);
    std::puts("PASS: nonexistent handles, monotonic identities, per-owner quota and global capacity");
    std::puts("[PASS] Foreground ownership host acceptance 3/3");
}
