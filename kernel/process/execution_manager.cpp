#include "execution_manager.h"
#include "startup_context.h"
#include "standard_streams.h"
#include "../loader/application_execution_policy.h"

namespace YuanxiangOS::Process {
namespace {
using Info = ExecutionManager::ExecutionInfo;
using Phase = ExecutionManager::Phase;

struct Record {
    Info info{};
    uint32_t cancel_status = 0;
};
Record records[ExecutionManager::Capacity]{};

bool main_context() {
    return Manager::ready() && !Manager::current_pid();
}

Record* lookup(uint32_t pid) {
    if (!pid) return nullptr;
    for (auto& record : records)
        if (record.info.pid == pid) return &record;
    return nullptr;
}

Result prepare_record(const Loader::ApplicationRegistry::Entry& entry,
                      uint32_t mode, bool supervised, uint32_t& pid) {
    Record* available = nullptr;
    for (auto& record : records) {
        if (!record.info.pid) {
            if (!available) available = &record;
            continue;
        }
        if (!supervised && record.info.app_id == entry.manifest.app_id &&
            entry.manifest.launch_policy == UserABI::LaunchPolicy::SingleInstance)
            return Result::Busy;
    }
    if (!available) return Result::CapacityExceeded;
    const uint32_t created = Manager::create_elf_process(entry.image, entry.bytes, true);
    if (!created) return Result::Failed;
    available->info = {created, entry.manifest.app_id, mode, Phase::Prepared, supervised};
    available->cancel_status = 0;
    pid = created;
    return Result::Ok;
}

bool cancel_record(Record& record) {
    const uint32_t pid = record.info.pid;
    ProcessInfo info{};
    if (!Manager::inspect(pid, info)) return false;
    if (info.state != State::Exited && info.state != State::Faulted &&
        !Manager::terminate(pid, record.cancel_status)) return false;
    if (!Manager::reap(pid)) return false;
    record = {};
    return true;
}
}

Result ExecutionManager::prepare(AppId id, uint32_t mode, uint32_t arguments, uint32_t& pid) {
    pid = 0;
    if (!main_context()) return Result::PermissionDenied;
    const auto& registry = Loader::application_registry();
    const auto result = Loader::ApplicationExecutionPolicy::ordinary(registry, id, mode, arguments);
    if (result != Result::Ok) return result;
    // CLI and DualMode startup ABI are not enabled by this milestone.
    const auto* entry = registry.find(id);
    if (mode != UserABI::GuiMode || entry->manifest.application_type != UserABI::ApplicationType::Gui)
        return Result::Unsupported;
    return prepare_record(*entry, mode, false, pid);
}

Result ExecutionManager::prepare(const StartupRequest& startup, uint32_t& pid) {
    pid = 0;
    if (!main_context()) return Result::PermissionDenied;
    if (!startup.argc || startup.argc > UserABI::StartupMaxArguments)
        return Result::InvalidArgument;
    const auto& registry = Loader::application_registry();
    const auto result = Loader::ApplicationExecutionPolicy::ordinary(
        registry, startup.app_id, startup.mode, startup.argc - 1u);
    if (result != Result::Ok) return result;
    const auto* entry = registry.find(startup.app_id);
    // Legacy GUI applications retain their original entry contract.
    // DualMode applications consume StartupContext in either execution mode.
    const auto type = entry->manifest.application_type;
    if (!((startup.mode == UserABI::CliMode &&
           (type == UserABI::ApplicationType::Cli || type == UserABI::ApplicationType::DualMode)) ||
          (startup.mode == UserABI::GuiMode && type == UserABI::ApplicationType::DualMode)))
        return Result::Unsupported;
    // Stream provisioning belongs to the subsequent descriptor milestone.
    if (startup.context_handle || startup.stdin_handle || startup.stdout_handle || startup.stderr_handle)
        return Result::InvalidArgument;
    uint32_t created = 0;
    const auto prepared = prepare_record(*entry, startup.mode, false, created);
    if (prepared != Result::Ok) return prepared;
    if (!Manager::configure_startup(created, startup)) {
        cancel(created, 0xffffffffu);
        return Result::InvalidArgument;
    }
    pid = created;
    return Result::Ok;
}

Result ExecutionManager::prepare_with_streams(const StartupRequest& startup, uint32_t owner,
                                               StandardPeers& peers, uint32_t& pid, bool kernel_input, bool kernel_output) {
    peers = {};
    pid = 0;
    if (!main_context()) return Result::PermissionDenied;
    if (startup.context_handle || startup.stdin_handle || startup.stdout_handle || startup.stderr_handle ||
        !startup.argc || startup.argc > UserABI::StartupMaxArguments) return Result::InvalidArgument;
    if (owner) {
        ProcessInfo info{};
        if (!Manager::inspect(owner, info) || info.state == State::Exited ||
            info.state == State::Faulted || info.state == State::Empty) return Result::PermissionDenied;
    }
    const auto& registry = Loader::application_registry();
    const auto policy = Loader::ApplicationExecutionPolicy::ordinary(
        registry, startup.app_id, startup.mode, startup.argc - 1u);
    if (policy != Result::Ok) return policy;
    const auto* entry = registry.find(startup.app_id);
    if (startup.mode != UserABI::CliMode ||
        (entry->manifest.application_type != UserABI::ApplicationType::Cli &&
         entry->manifest.application_type != UserABI::ApplicationType::DualMode)) return Result::Unsupported;
    uint32_t child = 0;
    const auto prepared = prepare_record(*entry, startup.mode, false, child);
    if (prepared != Result::Ok) return prepared;
    Tty::Endpoint masters[3]{}, slaves[3]{};
    const auto rollback = [&]() {
        for (uint32_t i = 0; i < 3; ++i)
            if (masters[i]) Tty::close(((kernel_input && i == 0) || (kernel_output && i == 1)) ? Tty::KernelOwner : owner, masters[i]);
        cancel(child, 0xffffffffu);
    };
    for (uint32_t i = 0; i < 3; ++i) {
        if (Tty::create(((kernel_input && i == 0) || (kernel_output && i == 1)) ? Tty::KernelOwner : owner, child, masters[i], slaves[i]) != Tty::Result::Ok) {
            rollback();
            return Result::CapacityExceeded;
        }
    }
    StartupRequest local = startup;
    local.stdin_handle = UserABI::Stdio::Stdin;
    local.stdout_handle = UserABI::Stdio::Stdout;
    local.stderr_handle = UserABI::Stdio::Stderr;
    if (!Manager::configure_standard_streams(child, slaves[0], slaves[1], slaves[2]) ||
        !Manager::configure_startup(child, local)) {
        rollback();
        return Result::InvalidArgument;
    }
    peers = {masters[0], masters[1], masters[2]};
    pid = child;
    return Result::Ok;
}

Result ExecutionManager::prepare_pipeline(const StartupRequest* requests, uint32_t count,
                                          uint32_t owner, PipelinePeers& peers,
                                          uint32_t (&pids)[MaxPipelineStages], bool kernel_errors, bool kernel_input, bool kernel_output) {
    peers = {};
    for (auto& pid : pids) pid = 0;
    if (!main_context()) return Result::PermissionDenied;
    if (!requests || count < 2 || count > MaxPipelineStages) return Result::InvalidArgument;
    if (owner) {
        ProcessInfo info{};
        if (!Manager::inspect(owner, info) || info.state == State::Exited ||
            info.state == State::Faulted || info.state == State::Empty) return Result::PermissionDenied;
    }
    const auto& registry = Loader::application_registry();
    for (uint32_t i = 0; i < count; ++i) {
        const auto& req = requests[i];
        if (!req.argc || req.argc > UserABI::StartupMaxArguments || req.context_handle ||
            req.stdin_handle || req.stdout_handle || req.stderr_handle || req.mode != UserABI::CliMode)
            return Result::InvalidArgument;
        const auto policy = Loader::ApplicationExecutionPolicy::ordinary(registry, req.app_id, req.mode, req.argc - 1u);
        if (policy != Result::Ok) return policy;
        const auto* entry = registry.find(req.app_id);
        if (!entry || (entry->manifest.application_type != UserABI::ApplicationType::Cli &&
                       entry->manifest.application_type != UserABI::ApplicationType::DualMode))
            return Result::Unsupported;
    }
    PipelinePeers local{};
    uint32_t children[MaxPipelineStages]{};
    Tty::Endpoint inputs[MaxPipelineStages]{}, outputs[MaxPipelineStages]{}, errors[MaxPipelineStages]{};
    const auto rollback = [&]() {
        if (local.input) Tty::close(kernel_input ? Tty::KernelOwner : owner, local.input);
        if (local.output) Tty::close(kernel_output ? Tty::KernelOwner : owner, local.output);
        for (auto endpoint : local.errors) if (endpoint) Tty::close(kernel_errors ? Tty::KernelOwner : owner, endpoint);
        for (auto child : children) if (child) cancel(child, 255);
    };
    for (uint32_t i = 0; i < count; ++i) {
        const auto result = prepare_record(*registry.find(requests[i].app_id), UserABI::CliMode, false, children[i]);
        if (result != Result::Ok) { rollback(); return result; }
    }
    if (Tty::create(kernel_input ? Tty::KernelOwner : owner, children[0], local.input, inputs[0]) != Tty::Result::Ok ||
        Tty::create(kernel_output ? Tty::KernelOwner : owner, children[count - 1], local.output, outputs[count - 1]) != Tty::Result::Ok) {
        rollback(); return Result::CapacityExceeded;
    }
    for (uint32_t i = 0; i + 1 < count; ++i) {
        if (Tty::create(children[i], children[i + 1], outputs[i], inputs[i + 1]) != Tty::Result::Ok) {
            rollback(); return Result::CapacityExceeded;
        }
    }
    for (uint32_t i = 0; i < count; ++i) {
        if (Tty::create(kernel_errors ? Tty::KernelOwner : owner, children[i], local.errors[i], errors[i]) != Tty::Result::Ok) {
            rollback(); return Result::CapacityExceeded;
        }
        StartupRequest startup = requests[i];
        startup.stdin_handle = UserABI::Stdio::Stdin;
        startup.stdout_handle = UserABI::Stdio::Stdout;
        startup.stderr_handle = UserABI::Stdio::Stderr;
        if (!Manager::configure_standard_streams(children[i], inputs[i], outputs[i], errors[i], i + 1 < count) ||
            !Manager::configure_startup(children[i], startup)) {
            rollback(); return Result::InvalidArgument;
        }
    }
    peers = local;
    for (uint32_t i = 0; i < count; ++i) pids[i] = children[i];
    return Result::Ok;
}
Result ExecutionManager::prepare_supervised(const FS::Entry& executable, AppId id,
                                            UserABI::ApplicationType type, uint32_t& pid) {
    pid = 0;
    if (!main_context()) return Result::PermissionDenied;
    const auto& registry = Loader::application_registry();
    if (!Loader::ApplicationExecutionPolicy::supervisor_identity_matches(registry, id, type, &executable))
        return Result::PermissionDenied;
    const auto* entry = registry.find(id);
    return prepare_record(*entry, entry->manifest.execution_modes, true, pid);
}

bool ExecutionManager::commit(uint32_t pid) {
    if (!main_context()) return false;
    auto* record = lookup(pid);
    if (!record || record->info.phase != Phase::Prepared) return false;
    if (!Manager::start_prepared(pid)) return false;
    record->info.phase = Phase::Started;
    return true;
}

bool ExecutionManager::cancel(uint32_t pid, uint32_t status) {
    if (!main_context()) return false;
    auto* record = lookup(pid);
    if (!record) return false;
    if (record->info.phase != Phase::Cancelling) {
        record->info.phase = Phase::Cancelling;
        record->cancel_status = status;
    }
    return cancel_record(*record);
}

bool ExecutionManager::reap(uint32_t pid) {
    if (!main_context()) return false;
    auto* record = lookup(pid);
    if (!record) return false;
    // A supervisor may terminate a prepared process when provisioning fails.
    // Manager::reap independently requires a terminal scheduler task.
    ProcessInfo info{};
    if (!Manager::inspect(pid, info) ||
        (info.state != State::Exited && info.state != State::Faulted)) return false;
    if (!Manager::reap(pid)) return false;
    *record = {};
    return true;
}

bool ExecutionManager::inspect(uint32_t pid, ExecutionInfo& output) {
    output = {};
    if (!main_context()) return false;
    const auto* record = lookup(pid);
    if (!record) return false;
    output = record->info;
    return true;
}

uint32_t ExecutionManager::active_count() {
    if (!main_context()) return 0;
    uint32_t count = 0;
    for (const auto& record : records) if (record.info.pid) ++count;
    return count;
}

void ExecutionManager::poll() {
    if (!main_context()) return;
    for (auto& record : records)
        if (record.info.pid && record.info.phase == Phase::Cancelling)
            cancel_record(record);
}

}
