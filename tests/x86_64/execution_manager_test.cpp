#include "../../kernel/process/execution_manager.h"
#include "../../kernel/process/startup_context.h"
#include "../../kernel/process/standard_streams.h"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <vector>

using namespace YuanxiangOS;
using namespace YuanxiangOS::Process;
using namespace YuanxiangOS::Loader;
namespace U = YuanxiangOS::UserABI;

// Deterministic process backend for host-only transaction testing.
// Real scheduling and memory reclamation require separate QEMU acceptance.
namespace {
ProcessInfo processes[MaxProcesses]{};
bool prepared[MaxProcesses]{};
StandardStreams streams[MaxProcesses]{};
uint32_t next_pid = 1;
bool ready = true;
uint32_t running = 0;
bool reject_create = false;
bool reject_start = false;
bool reject_terminate = false;
bool reject_reap = false;

int index_for(uint32_t pid) {
    if (!pid) return -1;
    for (uint32_t i = 0; i < MaxProcesses; ++i)
        if (processes[i].pid == pid) return static_cast<int>(i);
    return -1;
}
}

namespace YuanxiangOS::Process {
bool Manager::ready() { return ::ready; }
uint32_t Manager::current_pid() { return running; }
uint32_t Manager::create_elf_process(const void* image, uint32_t bytes, bool deferred) {
    if (reject_create || !image || !bytes || !deferred) return 0;
    for (uint32_t i = 0; i < MaxProcesses; ++i) {
        if (processes[i].pid) continue;
        processes[i] = {};
        processes[i].pid = next_pid++;
        processes[i].state = State::Ready;
        prepared[i] = true;
        return processes[i].pid;
    }
    return 0;
}
bool Manager::configure_standard_streams(uint32_t pid, uint32_t input, uint32_t output, uint32_t error, bool allow_pipe_master) {
    const int i = index_for(pid);
    return i >= 0 && prepared[i] && processes[i].state == State::Ready &&
           streams[i].bind(pid, input, output, error, allow_pipe_master);
}
bool Manager::configure_startup(uint32_t pid, const StartupRequest& request) {
    const int i = index_for(pid);
    StartupImage image;
    return i >= 0 && prepared[i] && processes[i].state == State::Ready &&
           image.build(request, UserStackTop - UserABI::StartupMaxBytes);
}
bool Manager::start_prepared(uint32_t pid) {
    const int i = index_for(pid);
    if (reject_start || i < 0 || !prepared[i] || processes[i].state != State::Ready) return false;
    prepared[i] = false;
    return true;
}
bool Manager::inspect(uint32_t pid, ProcessInfo& output) {
    const int i = index_for(pid);
    if (i < 0) return false;
    output = processes[i];
    return true;
}
bool Manager::terminate(uint32_t pid, uint32_t status) {
    const int i = index_for(pid);
    if (reject_terminate || i < 0) return false;
    Tty::release_owner(pid);
    processes[i].state = State::Exited;
    processes[i].exit_code = status;
    prepared[i] = false;
    return true;
}
bool Manager::reap(uint32_t pid) {
    const int i = index_for(pid);
    if (reject_reap || i < 0 || (processes[i].state != State::Exited && processes[i].state != State::Faulted)) return false;
    Tty::release_owner(pid);
    streams[i] = {};
    processes[i] = {};
    prepared[i] = false;
    return true;
}
}

struct Fixture {
    std::vector<uint8_t> bytes;
    FS::Entry file{};
    explicit Fixture(const char* path) {
        std::ifstream stream(path, std::ios::binary | std::ios::ate);
        assert(stream);
        const auto size = stream.tellg();
        assert(size > 0 && size <= 4 * 1024 * 1024);
        bytes.resize(static_cast<size_t>(size));
        stream.seekg(0);
        assert(stream.read(reinterpret_cast<char*>(bytes.data()), size));
        file = {path, bytes.data(), static_cast<uint32_t>(bytes.size()), false, nullptr, 0};
    }
};

using EM = ExecutionManager;

static void launch_transaction(AppId gui) {
    uint32_t pid = 0, duplicate = 999;
    EM::ExecutionInfo info{};
    assert(EM::prepare(gui, U::GuiMode, 0, pid) == Result::Ok && pid);
    assert(EM::inspect(pid, info) && info.phase == EM::Phase::Prepared);
    assert(info.app_id == gui && !info.supervised && prepared[index_for(pid)]);
    assert(EM::prepare(gui, U::GuiMode, 0, duplicate) == Result::Busy && !duplicate);
    assert(!EM::reap(pid));
    reject_start = true;
    assert(!EM::commit(pid));
    assert(EM::inspect(pid, info) && info.phase == EM::Phase::Prepared);
    reject_start = false;
    assert(EM::commit(pid) && !EM::commit(pid));
    assert(EM::inspect(pid, info) && info.phase == EM::Phase::Started);
    assert(!prepared[index_for(pid)]);
    assert(!EM::reap(pid));
    assert(Manager::terminate(pid, 42));
    EM::poll();
    ProcessInfo exited{};
    assert(Manager::inspect(pid, exited) && exited.exit_code == 42);
    assert(EM::reap(pid) && !EM::inspect(pid, info));
    assert(!EM::commit(pid) && !EM::cancel(pid, 0));
    assert(EM::active_count() == 0);
    std::puts("[PASS] Deferred transaction, single instance, failed commit, exit preservation and stale PID rejection");
}

static void cancellation(AppId gui) {
    uint32_t pid = 0;
    EM::ExecutionInfo info{};
    reject_create = true;
    assert(EM::prepare(gui, U::GuiMode, 0, pid) == Result::Failed && !pid);
    assert(EM::active_count() == 0);
    reject_create = false;
    assert(EM::prepare(gui, U::GuiMode, 0, pid) == Result::Ok);
    reject_terminate = true;
    assert(!EM::cancel(pid, 17));
    assert(EM::inspect(pid, info) && info.phase == EM::Phase::Cancelling);
    assert(!EM::commit(pid));
    EM::poll();
    assert(EM::active_count() == 1);
    reject_terminate = false;
    reject_reap = true;
    EM::poll();
    ProcessInfo stopped{};
    assert(Manager::inspect(pid, stopped) && stopped.state == State::Exited && stopped.exit_code == 17);
    assert(!EM::cancel(pid, 99));
    assert(EM::active_count() == 1);
    reject_reap = false;
    EM::poll();
    assert(!EM::inspect(pid, info) && !Manager::inspect(pid, stopped));
    assert(EM::active_count() == 0);
    std::puts("[PASS] Creation rollback, cancellation retry, retained ownership and eventual reclamation");
}

static void supervisor(const FS::Entry& service, AppId id, AppId gui) {
    uint32_t pid = 999;
    assert(EM::prepare(id, U::GuiMode, 0, pid) == Result::PermissionDenied && !pid);
    assert(EM::prepare_supervised(service, id, U::ApplicationType::Internal, pid) == Result::PermissionDenied);
    assert(EM::prepare_supervised(service, gui, U::ApplicationType::Service, pid) == Result::PermissionDenied);
    ready = false;
    assert(EM::prepare(gui, U::GuiMode, 0, pid) == Result::PermissionDenied);
    ready = true;
    running = 999;
    assert(EM::prepare_supervised(service, id, U::ApplicationType::Service, pid) == Result::PermissionDenied);
    running = 0;
    uint32_t pids[EM::Capacity]{};
    for (auto& p : pids) {
        assert(EM::prepare_supervised(service, id, U::ApplicationType::Service, p) == Result::Ok);
        EM::ExecutionInfo info{};
        assert(EM::inspect(p, info) && info.supervised && info.mode == U::ServiceMode);
        assert(info.phase == EM::Phase::Prepared);
    }
    assert(EM::active_count() == EM::Capacity);
    assert(EM::prepare_supervised(service, id, U::ApplicationType::Service, pid) == Result::CapacityExceeded && !pid);
    // Supervisor provisioning failure before commit must remain reclaimable.
    assert(!EM::reap(pids[0]));
    assert(Manager::terminate(pids[0], 3));
    assert(EM::reap(pids[0]));
    assert(!EM::commit(pids[0]));
    for (uint32_t i = 1; i < EM::Capacity; ++i)
        assert(EM::cancel(pids[i], 0));
    assert(EM::active_count() == 0);
    std::puts("[PASS] Supervisor metadata isolation, kernel context checks and bounded execution capacity");
}

static void standard_launch(AppId cli) {
    const char* argv[] = {"startup-probe"};
    StartupRequest request{cli, U::CliMode, 1, argv, 0, nullptr, "/", 0, 0, 0, 0};
    EM::StandardPeers peers{};
    uint32_t pid = 0;
    assert(EM::prepare_with_streams(request, 999999, peers, pid) == Result::PermissionDenied);
    assert(!pid && !peers.input && !peers.output && !peers.error);
    request.stdout_handle = 123;
    assert(EM::prepare_with_streams(request, 0, peers, pid) == Result::InvalidArgument);
    request.stdout_handle = 0;
    assert(EM::prepare_with_streams(request, 0, peers, pid) == Result::Ok);
    assert(pid && peers.input && peers.output && peers.error);
    assert(peers.input != peers.output && peers.output != peers.error && peers.input != peers.error);
    assert(Tty::owner_endpoint_count(pid) == 3);
    assert(Tty::statistics().active_sessions == 3);
    const int index = index_for(pid);
    assert(index >= 0 && prepared[index]);
    assert(streams[index].resolve(U::Stdio::Stdin, U::Stdio::Readable));
    assert(EM::commit(pid));
    assert(EM::cancel(pid, 0));
    assert(!Tty::owner_endpoint_count(pid));
    for (auto master : {peers.input, peers.output, peers.error})
        assert(Tty::close(0, master) == Tty::Result::Ok);
    assert(!Tty::statistics().active_sessions && !EM::active_count());

    request.cwd = "relative";
    assert(EM::prepare_with_streams(request, 0, peers, pid) == Result::InvalidArgument);
    assert(!pid && !peers.input && !peers.output && !peers.error);
    assert(!Tty::statistics().active_sessions && !EM::active_count());
    request.cwd = "/";
    constexpr uint32_t occupied = Tty::MaxSessions - 1;
    Tty::Endpoint masters[occupied]{}, slaves[occupied]{};
    for (uint32_t i = 0; i < occupied; ++i)
        assert(Tty::create(20000 + i, 10000 + i, masters[i], slaves[i]) == Tty::Result::Ok);
    assert(EM::prepare_with_streams(request, 0, peers, pid) == Result::CapacityExceeded);
    assert(!pid && !peers.input && !peers.output && !peers.error);
    assert(Tty::statistics().active_sessions == occupied && Tty::statistics().active_endpoints == 2 * occupied);
    assert(!EM::active_count());
    for (uint32_t i = 0; i < occupied; ++i) {
        assert(Tty::close(20000 + i, masters[i]) == Tty::Result::Ok);
        assert(Tty::close(10000 + i, slaves[i]) == Tty::Result::Ok);
    }
    assert(!Tty::statistics().active_sessions);
    std::puts("[PASS] Standard stream launch, ownership, invalid startup and partial allocation rollback");
}

static void pipeline_launch(AppId cli) {
    const char* argv[] = {"startup-probe"};
    StartupRequest request{cli, U::CliMode, 1, argv, 0, nullptr, "/", 0, 0, 0, 0};
    StartupRequest requests[] = {request, request, request};
    EM::PipelinePeers peers{};
    uint32_t pids[EM::MaxPipelineStages]{};
    assert(EM::prepare_pipeline(requests, 1, 0, peers, pids) == Result::InvalidArgument);
    assert(EM::prepare_pipeline(requests, 3, 999999, peers, pids) == Result::PermissionDenied);
    requests[1].stdout_handle = 123;
    assert(EM::prepare_pipeline(requests, 3, 0, peers, pids) == Result::InvalidArgument);
    requests[1] = request;
    assert(!EM::active_count() && !Tty::statistics().active_sessions);
    for (uint32_t count = 2; count <= 3; ++count) {
        assert(EM::prepare_pipeline(requests, count, 0, peers, pids) == Result::Ok);
        assert(EM::active_count() == count);
        assert(Tty::statistics().active_sessions == 2 * count + 1);
        assert(Tty::owner_endpoint_count(0) == count + 2);
        for (uint32_t i = 0; i < count; ++i) {
            EM::ExecutionInfo info{};
            assert(EM::inspect(pids[i], info) && info.phase == EM::Phase::Prepared);
            assert(prepared[index_for(pids[i])]);
            assert(Tty::owner_endpoint_count(pids[i]) == 3);
        }
        for (uint32_t i = 0; i < count; ++i) assert(EM::commit(pids[i]));
        for (uint32_t i = 0; i < count; ++i) assert(EM::cancel(pids[i], 130));
        assert(Tty::close(0, peers.input) == Tty::Result::Ok);
        assert(Tty::close(0, peers.output) == Tty::Result::Ok);
        for (uint32_t i = 0; i < count; ++i) assert(Tty::close(0, peers.errors[i]) == Tty::Result::Ok);
        assert(!EM::active_count() && !Tty::statistics().active_sessions);
        assert(!Tty::statistics().active_endpoints);
    }
    std::puts("[PASS] Two/three-stage preparation gates, stream topology and complete reclamation");
    requests[2].cwd = "relative";
    assert(EM::prepare_pipeline(requests, 3, 0, peers, pids) == Result::InvalidArgument);
    requests[2] = request;
    assert(!EM::active_count() && !Tty::statistics().active_sessions);
    constexpr uint32_t occupied = Tty::MaxSessions - 6;
    Tty::Endpoint masters[occupied]{}, slaves[occupied]{};
    for (uint32_t i = 0; i < occupied; ++i)
        assert(Tty::create(20000 + i, 10000 + i, masters[i], slaves[i]) == Tty::Result::Ok);
    assert(EM::prepare_pipeline(requests, 3, 0, peers, pids) == Result::CapacityExceeded);
    assert(!EM::active_count() && !peers.input && !peers.output);
    for (auto pid : pids) assert(!pid);
    for (auto endpoint : peers.errors) assert(!endpoint);
    assert(Tty::statistics().active_sessions == occupied && Tty::statistics().active_endpoints == 2 * occupied);
    for (uint32_t i = 0; i < occupied; ++i) {
        assert(Tty::close(20000 + i, masters[i]) == Tty::Result::Ok);
        assert(Tty::close(10000 + i, slaves[i]) == Tty::Result::Ok);
    }
    std::puts("[PASS] Pipeline invalid startup and partial capacity allocation rollback");
}
static void dual_mode_launch(AppId dual) {
    const char* argv[] = {"dual-probe"};
    StartupRequest request{dual, U::GuiMode, 1, argv, 0, nullptr, "/", 0, 0, 0, 0};
    uint32_t pid = 0, second = 0;
    EM::ExecutionInfo info{};
    EM::StandardPeers peers{};
    assert(EM::prepare(dual, U::GuiMode, 0, pid) == Result::Unsupported && !pid);
    assert(EM::prepare(request, pid) == Result::Ok && pid);
    assert(EM::inspect(pid, info) && info.mode == U::GuiMode && !info.supervised);
    assert(EM::prepare_with_streams(request, 0, peers, second) == Result::Unsupported);
    request.mode = U::CliMode;
    assert(EM::prepare_with_streams(request, 0, peers, second) == Result::Busy && !second);
    assert(EM::commit(pid));
    assert(EM::cancel(pid, 0));
    assert(EM::prepare_with_streams(request, 0, peers, pid) == Result::Ok);
    assert(EM::inspect(pid, info) && info.mode == U::CliMode && !info.supervised);
    assert(Tty::owner_endpoint_count(pid) == 3);
    request.mode = U::GuiMode;
    assert(EM::prepare(request, second) == Result::Busy && !second);
    assert(EM::commit(pid));
    assert(EM::cancel(pid, 0));
    for (auto master : {peers.input, peers.output, peers.error})
        assert(Tty::close(0, master) == Tty::Result::Ok);
    request.mode = U::ServiceMode;
    assert(EM::prepare(request, pid) == Result::PermissionDenied && !pid);
    assert(!EM::active_count() && !Tty::statistics().active_sessions);
    std::puts("[PASS] DualMode explicit startup, cross-mode single instance, stream ownership and supervisor denial");
}

int main(int argc, char** argv) {
    assert(argc == 4 || argc == 5);
    Fixture gui(argv[1]), service(argv[2]), cli(argv[3]);
    AppId gui_id = 0, service_id = 0;
    auto& registry = application_registry();
    assert(registry.register_executable(gui.file, &gui_id) == Result::Ok);
    assert(registry.register_executable(service.file, &service_id) == Result::Ok);
    launch_transaction(gui_id);
    cancellation(gui_id);
    supervisor(service.file, service_id, gui_id);
    AppId cli_id = 0;
    assert(registry.register_executable(cli.file, &cli_id) == Result::Ok);
    standard_launch(cli_id);
    pipeline_launch(cli_id);
    if (argc == 5) {
        Fixture dual(argv[4]);
        AppId dual_id = 0;
        assert(registry.register_executable(dual.file, &dual_id) == Result::Ok);
        dual_mode_launch(dual_id);
        std::puts("[PASS] Execution Manager transaction host acceptance 7/7");
    } else {
        std::puts("[PASS] Execution Manager transaction host acceptance 6/6");
    }
}
