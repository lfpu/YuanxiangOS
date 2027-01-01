#include "foreground_execution.h"
#include "execution_manager.h"
#include "startup_context.h"
#include "capabilities.h"
#include "tty.h"
#include "../loader/shell_command_resolver.h"
#include "../apps/application_manager.h"
#include "../fs.h"
#include "../../sdk/include/yuanxiangos/shell_pipeline.h"
#include "redirect_store.h"

namespace YuanxiangOS::Process::Foreground {
namespace {
struct Record {
    uint32_t owner;
    uint32_t child;
    ABI::LaunchInfo info;
    ABI::LaunchRequest request;
    uint32_t pipeline_children[ExecutionManager::MaxPipelineStages];
    uint32_t pipeline_errors[ExecutionManager::MaxPipelineStages];
    uint32_t pipeline_count;
    uint32_t error_master;
    uint32_t error_cursor;
    bool pipeline_faulted;
    bool pipeline_finished;
    bool redirect_failed;
    bool redirect_output_pending;
    Tty::Endpoint redirect_output;
    Vfs::FileHandle redirect_file;
    bool redirect_temp_input;
    char redirect_temp_path[Shell::PathCapacity];
    uint32_t redirect_temp_position;
    Tty::Endpoint redirect_input;
    uint32_t redirect_offset;
    uint32_t redirect_bytes;
    uint8_t redirect_buffer[Tty::TransferCapacity];
    bool background;
    bool cancel;
    bool release;
};
Record records[Capacity]{};
Redirect::Store redirect_store;
uint64_t next_handle = 1;

bool authorized(uint32_t owner) {
    return owner && (Manager::has_capabilities(owner, Capability::ApplicationLaunch) ||
                 Manager::has_capabilities(owner, Capability::CliApplicationLaunch));
}

Record* lookup(uint32_t owner, uint32_t handle) {
    if (!owner || !handle) return nullptr;
    for (auto& record : records)
        if (record.owner == owner && record.info.handle == handle) return &record;
    return nullptr;
}

bool terminated(uint32_t state) {
    return state == ABI::Completed || state == ABI::Faulted || state == ABI::Cancelled ||
           state == ABI::GuiStarted || state == ABI::LaunchFailed;
}

int32_t error(Result result) {
    switch (result) {
    case Result::Ok: return 0;
    case Result::NotFound: return ABI::NotFound;
    case Result::PermissionDenied: return UserABI::PermissionDenied;
    case Result::Unsupported: return ABI::Unsupported;
    case Result::CapacityExceeded: return ABI::CapacityExceeded;
    case Result::Busy: return ABI::Busy;
    case Result::InvalidArgument: return UserABI::InvalidArgument;
    default: return -5;
    }
}

void close_redirect_input(Record& record) {
    if (record.redirect_file) Vfs::close(record.redirect_file);
    if (record.redirect_input) Tty::close(Tty::KernelOwner, record.redirect_input);
    record.redirect_file = Vfs::InvalidHandle;
    record.redirect_input = 0;
    record.redirect_offset = record.redirect_bytes = 0;
    if (record.redirect_temp_input)
        redirect_store.release_reader(record.owner, record.redirect_temp_path);
    record.redirect_temp_input = false;
    record.redirect_temp_position = 0;
    record.redirect_temp_path[0] = 0;
}

bool pump_redirect_input(Record& record) {
    if ((!record.redirect_file && !record.redirect_temp_input) || !record.redirect_input) return true;
    if (record.redirect_offset == record.redirect_bytes) {
        record.redirect_offset = record.redirect_bytes = 0;
        if (record.redirect_temp_input) {
            const auto result = redirect_store.read(record.owner, record.redirect_temp_path,
                record.redirect_temp_position, record.redirect_buffer,
                sizeof(record.redirect_buffer), record.redirect_bytes);
            if (result != Redirect::Result::Ok) { close_redirect_input(record); return false; }
            record.redirect_temp_position += record.redirect_bytes;
        } else {
            const auto result = Vfs::read(record.redirect_file, record.redirect_buffer,
                sizeof(record.redirect_buffer), record.redirect_bytes);
            if (result != Vfs::Result::Ok) { close_redirect_input(record); return false; }
        }
        if (!record.redirect_bytes) { close_redirect_input(record); return true; }
    }
    uint32_t written = 0;
    const auto result = Tty::write(Tty::KernelOwner, record.redirect_input,
                                  record.redirect_buffer + record.redirect_offset,
                                  record.redirect_bytes - record.redirect_offset, written);
    if (result == Tty::Result::WouldBlock) return true;
    if (result == Tty::Result::PeerClosed) { close_redirect_input(record); return true; }
    if (result != Tty::Result::Ok) { close_redirect_input(record); return false; }
    record.redirect_offset += written;
    return true;
}
void abort_redirect_output(Record& record) {
    if (record.redirect_output) Tty::close(Tty::KernelOwner, record.redirect_output);
    record.redirect_output = 0;
    if (record.redirect_output_pending)
        redirect_store.abort(record.owner, record.info.handle);
    record.redirect_output_pending = false;
}

bool pump_redirect_output(Record& record) {
    if (!record.redirect_output) return true;
    // Consume at most one bounded transfer per scheduler poll.
    uint8_t buffer[Tty::TransferCapacity]{};
    uint32_t transferred = 0;
    const auto result = Tty::read(Tty::KernelOwner, record.redirect_output,
                                  buffer, sizeof(buffer), transferred);
    if (result == Tty::Result::WouldBlock) return true;
    if (result != Tty::Result::Ok) return false;
    if (!transferred) {
        Tty::close(Tty::KernelOwner, record.redirect_output);
        record.redirect_output = 0;
        return true;
    }
    return redirect_store.write(record.owner, record.info.handle, buffer, transferred) == Redirect::Result::Ok;
}

bool finish_redirect_output(Record& record, bool successful) {
    if (!record.redirect_output_pending) return true;
    if (!successful) { abort_redirect_output(record); return true; }
    if (record.redirect_output) return false;
    const auto result = redirect_store.commit(record.owner, record.info.handle);
    if (result != Redirect::Result::Ok) {
        abort_redirect_output(record);
        record.redirect_failed = true;
    }
    record.redirect_output_pending = false;
    return true;
}

void fail(Record& record, int32_t status) {
    abort_redirect_output(record);
    close_redirect_input(record);
    record.info.state = ABI::LaunchFailed;
    record.info.exit_status = static_cast<uint32_t>(status);
}

void close_peers(Record& record) {
    abort_redirect_output(record);
    close_redirect_input(record);
    const uint32_t endpoints[] = {record.info.input, record.info.output, record.info.error};
    for (auto endpoint : endpoints)
        if (endpoint) Tty::close(record.owner, endpoint);
    record.info.input = record.info.output = record.info.error = 0;
}

bool cancel_pipeline(Record& record, uint32_t status) {
    bool complete = true;
    for (auto& child : record.pipeline_children) {
        if (!child) continue;
        ExecutionManager::ExecutionInfo current{};
        if (!ExecutionManager::inspect(child, current) || ExecutionManager::cancel(child, status)) child = 0;
        else complete = false;
    }
    return complete;
}

void close_pipeline_errors(Record& record) {
    for (auto& endpoint : record.pipeline_errors) {
        if (endpoint) Tty::close(0, endpoint);
        endpoint = 0;
    }
    if (record.error_master) Tty::close(0, record.error_master);
    record.error_master = 0;
}
void launch_pipeline(Record& record, const Shell::Pipeline& plan, const char* cwd) {
    StartupRequest requests[ExecutionManager::MaxPipelineStages]{};
    const char* argv[ExecutionManager::MaxPipelineStages][Shell::ArgumentCapacity]{};
    const char* envp[] = {"PATH=/Applications"};
    for (uint32_t i = 0; i < plan.count; ++i) {
        AppId app = 0;
        uint32_t mode = 0;
        const auto& args = plan.stages[i];
        const auto result = Loader::ShellCommandResolver::resolve(Loader::application_registry(), args, cwd, app, mode);
        if (result != Result::Ok) { fail(record, error(result)); return; }
        if (mode != UserABI::CliMode) { fail(record, ABI::Unsupported); return; }
        for (uint32_t n = 0; n < args.count; ++n) argv[i][n] = args.at(n);
        requests[i] = {app, mode, args.count, argv[i], 1, envp, cwd, 0, 0, 0, 0};
    }
    ExecutionManager::PipelinePeers peers{};
    // Stage stderr peers belong to the kernel aggregator. External stdin
    // and stdout must remain session-owned, so provisioning needs separate owners.
    const auto result = ExecutionManager::prepare_pipeline(requests, plan.count, record.owner, peers, record.pipeline_children, true, (record.redirect_file != Vfs::InvalidHandle || record.redirect_temp_input), record.redirect_output_pending);
    if (result != Result::Ok) { fail(record, error(result)); return; }
    record.pipeline_count = plan.count;
    if (record.redirect_file || record.redirect_temp_input) record.redirect_input = peers.input;
        else record.info.input = peers.input;
    if (record.redirect_output_pending) record.redirect_output = peers.output;
    else record.info.output = peers.output;
    for (uint32_t i = 0; i < plan.count; ++i) record.pipeline_errors[i] = peers.errors[i];
    if (Tty::create(0, record.owner, record.error_master, record.info.error) != Tty::Result::Ok) {
        close_pipeline_errors(record);
        close_peers(record);
        cancel_pipeline(record, 255);
        fail(record, ABI::CapacityExceeded);
        return;
    }
    for (uint32_t i = 0; i < plan.count; ++i) {
        if (!ExecutionManager::commit(record.pipeline_children[i])) {
            close_pipeline_errors(record);
            close_peers(record);
            cancel_pipeline(record, 255);
            fail(record, -5);
            return;
        }
    }
    if (record.background && record.info.input) {
            Tty::close(record.owner, record.info.input);
            record.info.input = 0;
        }
        record.info.state = ABI::Running;
}
// Aggregate independent stage stderr streams without consuming bytes
// until the bounded destination transport accepts them.
bool pump_pipeline_errors(Record& record) {
    if (!record.error_master) return true;
    bool remaining = false;
    for (uint32_t n = 0; n < record.pipeline_count; ++n) {
        const uint32_t i = (record.error_cursor + n) % record.pipeline_count;
        auto& endpoint = record.pipeline_errors[i];
        if (!endpoint) continue;
        char buffer[Tty::TransferCapacity];
        uint32_t bytes = 0;
        const auto result = Tty::peek(0, endpoint, buffer, sizeof(buffer), bytes);
        if (result == Tty::Result::WouldBlock) { remaining = true; continue; }
        if (result != Tty::Result::Ok || !bytes) {
            Tty::close(0, endpoint);
            endpoint = 0;
            continue;
        }
        uint32_t written = 0;
        const auto sent = Tty::write(0, record.error_master, buffer, bytes, written);
        if (sent == Tty::Result::PeerClosed || sent == Tty::Result::InvalidEndpoint) {
            close_pipeline_errors(record);
            return true;
        }
        if (sent == Tty::Result::Ok && written) Tty::consume(0, endpoint, written);
        remaining = true;
    }
    record.error_cursor = (record.error_cursor + 1u) % record.pipeline_count;
    if (!remaining) {
        Tty::close(0, record.error_master);
        record.error_master = 0;
    }
    return !remaining;
}
bool cleanup(Record& record) {
    close_pipeline_errors(record);
    if (!cancel_pipeline(record, 130)) return false;
    close_peers(record);
    if (record.child) {
        ExecutionManager::ExecutionInfo current{};
        if (ExecutionManager::inspect(record.child, current) &&
            !ExecutionManager::cancel(record.child, 130)) return false;
        record.child = 0;
    }
    record = {};
    return true;
}
}

int32_t submit(uint32_t owner, const ABI::LaunchRequest& request) {
    if (!authorized(owner)) return UserABI::PermissionDenied;
    if (request.version != ABI::LaunchVersion || request.struct_size != sizeof(request) ||
        request.command[Shell::CommandLineCapacity] || request.cwd[Shell::PathCapacity-1] ||
        request.reserved[0] || request.reserved[1] || request.reserved[2]) return UserABI::InvalidArgument;
    Shell::Pipeline plan{};
    const bool background = plan.parse(request.command) == Shell::PipelineResult::Ok && plan.background;
    Record* available = nullptr;
    uint32_t background_count = 0;
    for (auto& record : records) {
        if (record.owner == owner) {
            if (record.background) ++background_count;
            else if (!background) return ABI::Busy;
        }
        if (!record.owner && !available) available = &record;
    }
    if (background && background_count >= 2) return ABI::CapacityExceeded;
    if (!available || next_handle > 0x7fffffffu) return ABI::CapacityExceeded;
    available->owner = owner;
    available->request = request;
    available->background = background;
    available->info.handle = static_cast<uint32_t>(next_handle++);
    available->info.state = ABI::Pending;
    return static_cast<int32_t>(available->info.handle);
}

int32_t inspect(uint32_t owner, uint32_t handle, ABI::LaunchInfo& output) {
    output = {};
    if (!authorized(owner)) return UserABI::PermissionDenied;
    const auto* record = lookup(owner, handle);
    if (!record) return ABI::NotFound;
    output = record->info;
    return 0;
}

int32_t request_cancel(uint32_t owner, uint32_t handle) {
    if (!authorized(owner)) return UserABI::PermissionDenied;
    auto* record = lookup(owner, handle);
    if (!record) return ABI::NotFound;
    if (!terminated(record->info.state)) record->cancel = true;
    return 0;
}

int32_t request_release(uint32_t owner, uint32_t handle) {
    if (!authorized(owner)) return UserABI::PermissionDenied;
    auto* record = lookup(owner, handle);
    if (!record) return ABI::NotFound;
    record->release = true;
    return 0;
}

int32_t command_at(uint32_t owner, uint32_t index, ABI::CommandInfo& output) {
    if (!authorized(owner)) return UserABI::PermissionDenied;
    const bool allow_gui = Manager::has_capabilities(owner, Capability::ApplicationLaunch);
    output = {};
    const auto& registry = Loader::application_registry();
    uint32_t visible = 0;
    for (uint32_t i = 0; i < registry.count(); ++i) {
        const auto* entry = registry.at(i);
        const auto& m = entry->manifest;
        if (m.launch_policy == UserABI::LaunchPolicy::SupervisorOnly ||
            (m.application_type != UserABI::ApplicationType::Gui &&
             m.application_type != UserABI::ApplicationType::Cli &&
             m.application_type != UserABI::ApplicationType::DualMode)) continue;
        if (!allow_gui && !(m.execution_modes & UserABI::CliMode)) continue;
        if (visible++ != index) continue;
        if (!registry.verify_identity(*entry)) return UserABI::PermissionDenied;
        output.app_id = m.app_id;
        output.execution_modes = m.execution_modes;
        output.max_arguments = m.max_arguments;
        output.alias_count = m.alias_count;
        for (uint32_t n = 0; n < sizeof(output.command); ++n) output.command[n] = m.command[n];
        for (uint32_t a = 0; a < 4; ++a)
            for (uint32_t n = 0; n < ABI::CommandCapacity; ++n) output.aliases[a][n] = m.aliases[a][n];
        return 1;
    }
    return 0;
}

void release_owner(uint32_t owner) {
    if (!owner) return;
    redirect_store.release_owner(owner);
    for (auto& record : records) {
        if (record.owner == owner) record.release = true;
    }
}

void poll() {
    if (Manager::current_pid()) return;
    for (auto& record : records) {
        if (!record.owner) continue;
        if (!authorized(record.owner) || record.release) {
            if (!authorized(record.owner)) redirect_store.release_owner(record.owner);
            cleanup(record);
            continue;
        }
        if (record.cancel && !terminated(record.info.state)) {
            abort_redirect_output(record);
            close_redirect_input(record);
            if (!cancel_pipeline(record, 130)) continue;
            close_pipeline_errors(record);
            if (record.child) {
                ExecutionManager::ExecutionInfo current{};
                if (ExecutionManager::inspect(record.child, current) &&
                    !ExecutionManager::cancel(record.child, 130)) continue;
                record.child = 0;
            }
            record.info.state = record.redirect_failed ? ABI::LaunchFailed : ABI::Cancelled;
            record.info.exit_status = record.redirect_failed ? static_cast<uint32_t>(-5) : 130u;
            continue;
        }
        if (record.info.state == ABI::Running && !pump_redirect_input(record)) {
            record.redirect_failed = true;
            record.cancel = true;
            continue;
        }
        if (record.info.state == ABI::Running && !pump_redirect_output(record)) {
            record.redirect_failed = true;
            record.cancel = true;
            continue;
        }
        if (record.info.state == ABI::Running && record.pipeline_count) {
            const bool errors_done = pump_pipeline_errors(record);
            bool complete = true;
            for (uint32_t i = 0; i < record.pipeline_count; ++i) {
                auto& child = record.pipeline_children[i];
                if (!child) continue;
                ProcessInfo info{};
                if (!Manager::inspect(child, info)) {
                    record.pipeline_faulted = true;
                    record.info.fault_vector = 0;
                    record.cancel = true;
                    complete = false;
                    continue;
                }
                if (info.state != State::Exited && info.state != State::Faulted) {
                    complete = false;
                    continue;
                }
                if (!ExecutionManager::reap(child)) { complete = false; continue; }
                child = 0;
                if (info.state == State::Faulted) {
                    record.pipeline_faulted = true;
                    record.info.fault_vector = info.fault_vector;
                    record.info.exit_status = 128u + info.fault_vector;
                } else if (i + 1 == record.pipeline_count && !record.pipeline_faulted) {
                    record.info.exit_status = info.exit_code;
                }
            }
            if (complete && errors_done) {
                close_redirect_input(record);
                if (!finish_redirect_output(record, !record.pipeline_faulted && record.info.exit_status == 0)) continue;
                record.info.state = record.redirect_failed ? ABI::LaunchFailed :
                    record.pipeline_faulted ? ABI::Faulted : ABI::Completed;
                if (record.redirect_failed) record.info.exit_status = static_cast<uint32_t>(-5);
                record.pipeline_finished = true;
            }
            continue;
        }
        if (record.info.state == ABI::Running) {
            ProcessInfo info{};
            if (!Manager::inspect(record.child, info)) { fail(record, -5); continue; }
            if (info.state != State::Exited && info.state != State::Faulted) continue;
            if (record.redirect_output_pending && record.redirect_output && info.state == State::Exited && info.exit_code == 0) continue;
            if (!ExecutionManager::reap(record.child)) continue;
            finish_redirect_output(record, info.state == State::Exited && info.exit_code == 0);
            record.child = 0;
            close_redirect_input(record);
            record.info.state = record.redirect_failed ? ABI::LaunchFailed :
                info.state == State::Faulted ? ABI::Faulted : ABI::Completed;
            record.info.exit_status = record.redirect_failed ? static_cast<uint32_t>(-5) : info.exit_code;
            record.info.fault_vector = info.fault_vector;
            continue;
        }
        if (record.info.state != ABI::Pending) continue;
        Shell::Pipeline plan{};
        if (plan.parse(record.request.command) != Shell::PipelineResult::Ok) {
            fail(record, UserABI::InvalidArgument);
            continue;
        }
        Shell::Arguments args = plan.stages[0];
        char cwd[Shell::PathCapacity]{};
        if (!Shell::normalize_path("/", record.request.cwd, cwd)) {
            fail(record, UserABI::InvalidArgument);
            continue;
        }
        const auto* directory = FS::find(cwd);
        if (!directory || !directory->is_directory) { fail(record, ABI::NotFound); continue; }
        if (plan.input_path.count) {
            char path[Shell::PathCapacity]{};
            if (!Shell::normalize_path(cwd, plan.input_path.at(0), path)) {
                fail(record, UserABI::InvalidArgument);
                continue;
            }
            if (Redirect::valid_path(path)) {
                const auto opened = redirect_store.acquire_reader(record.owner, path);
                if (opened != Redirect::Result::Ok) {
                    fail(record, opened == Redirect::Result::Busy ? ABI::Busy : ABI::NotFound);
                    continue;
                }
                for (uint32_t i = 0; i < sizeof(record.redirect_temp_path); ++i) {
                    record.redirect_temp_path[i] = path[i];
                    if (!path[i]) break;
                }
                record.redirect_temp_input = true;
                record.redirect_temp_position = 0;
            } else {
                const auto opened = Manager::open_redirect_input(record.owner, path, record.redirect_file);
                if (opened != Vfs::Result::Ok) {
                    fail(record, opened == Vfs::Result::NotFound ? ABI::NotFound : UserABI::InvalidArgument);
                    continue;
                }
            }
        }
        if (plan.output_path.count) {
            char path[Shell::PathCapacity];
            if (!Shell::normalize_path(cwd, plan.output_path.at(0), path) || !Redirect::valid_path(path)) {
                fail(record, UserABI::InvalidArgument);
                continue;
            }
            const auto result = redirect_store.begin(record.owner, record.info.handle, path, plan.append);
            if (result != Redirect::Result::Ok) {
                fail(record, result == Redirect::Result::Busy ? ABI::Busy :
                    result == Redirect::Result::CapacityExceeded ? ABI::CapacityExceeded : UserABI::InvalidArgument);
                continue;
            }
            record.redirect_output_pending = true;
        }
        if (plan.count > 1) {
            launch_pipeline(record, plan, cwd);
            continue;
        }
        AppId app = 0;
        uint32_t mode = 0;
        const auto resolved = Loader::ShellCommandResolver::resolve(
            Loader::application_registry(), args, cwd, app, mode);
        if (resolved != Result::Ok) { fail(record, error(resolved)); continue; }
        if (mode == UserABI::GuiMode) {
            if (record.background || record.redirect_file || record.redirect_temp_input || record.redirect_output_pending) { fail(record, ABI::Unsupported); continue; }
            // Restricted shell workers may resolve commands but must never
            // dispatch GUI applications or acquire local desktop authority.
            if (!Manager::has_capabilities(record.owner, Capability::ApplicationLaunch)) {
                fail(record, UserABI::PermissionDenied);
                continue;
            }
            AppInstanceHandle instance = 0;
            const auto result = ApplicationManager::launch(app, &instance);
            if (result != Result::Ok || !instance) fail(record, result == Result::Ok ? -5 : error(result));
            else record.info.state = ABI::GuiStarted;
            continue;
        }
        const char* argv[Shell::ArgumentCapacity]{};
        for (uint32_t i = 0; i < args.count; ++i) argv[i] = args.at(i);
        const char* envp[] = {"PATH=/Applications"};
        StartupRequest startup{app, mode, args.count, argv, 1, envp, cwd, 0, 0, 0, 0};
        ExecutionManager::StandardPeers peers{};
        const auto result = ExecutionManager::prepare_with_streams(startup, record.owner, peers, record.child, (record.redirect_file != Vfs::InvalidHandle || record.redirect_temp_input), record.redirect_output_pending);
        if (result != Result::Ok) { fail(record, error(result)); continue; }
        if (record.redirect_file || record.redirect_temp_input) record.redirect_input = peers.input;
        else record.info.input = peers.input;
        if (record.redirect_output_pending) record.redirect_output = peers.output;
        else record.info.output = peers.output;
        record.info.error = peers.error;
        if (!ExecutionManager::commit(record.child)) {
            close_peers(record);
            if (ExecutionManager::cancel(record.child, 255)) record.child = 0;
            fail(record, -5);
            continue;
        }
        if (record.background && record.info.input) {
            Tty::close(record.owner, record.info.input);
            record.info.input = 0;
        }
        record.info.state = ABI::Running;
    }
}

}
