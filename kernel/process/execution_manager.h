#ifndef YUANXIANGOS_EXECUTION_MANAGER_H
#define YUANXIANGOS_EXECUTION_MANAGER_H

#include "../loader/application_registry.h"
#include "process.h"

namespace YuanxiangOS::Process {

// Trusted BSP main-context execution transactions. PIDs are non-recycled
// identities. No application receives supervisor authority through this API.
class ExecutionManager {
public:
    static constexpr uint32_t Capacity = MaxProcesses;
    enum class Phase : uint8_t { Prepared, Started, Cancelling };

    struct ExecutionInfo {
        uint32_t pid;
        AppId app_id;
        uint32_t mode;
        Phase phase;
        bool supervised;
    };

    // Ordinary GUI/CLI metadata and identity checks. Launch remains deferred.
    static Result prepare(AppId app_id, uint32_t mode, uint32_t arguments, uint32_t& pid);
    // Versioned startup entry for CLI applications. Legacy GUI launch remains separate.
    static Result prepare(const StartupRequest& startup, uint32_t& pid);
    // Trusted session launch: allocate separate standard stream transports.
    // Returned master endpoints belong to the specified trusted session owner.
    struct StandardPeers {
        uint32_t input;
        uint32_t output;
        uint32_t error;
    };
    static Result prepare_with_streams(const StartupRequest& startup, uint32_t owner,
                                       StandardPeers& peers, uint32_t& pid, bool kernel_input = false, bool kernel_output = false);
    // Prepare every pipeline stage before releasing any execution gate.
    // On success, input/output belong to the session owner; each stage has
    // an independent stderr transport. Internal pipes belong only to children.
    static constexpr uint32_t MaxPipelineStages = 3;
    struct PipelinePeers {
        uint32_t input;
        uint32_t output;
        uint32_t errors[MaxPipelineStages];
    };
    static Result prepare_pipeline(const StartupRequest* requests, uint32_t count,
                                   uint32_t owner, PipelinePeers& peers,
                                   uint32_t (&pids)[MaxPipelineStages], bool kernel_errors = false, bool kernel_input = false, bool kernel_output = false);

    // Trusted supervisor entry only. Caller must enforce independent launch
    // authority, executable trust and all resource provisioning requirements.
    static Result prepare_supervised(const FS::Entry& executable, AppId expected_id,
                                     UserABI::ApplicationType expected_type, uint32_t& pid);

    static bool commit(uint32_t pid);
    static bool cancel(uint32_t pid, uint32_t status);
    static bool reap(uint32_t pid);
    static bool inspect(uint32_t pid, ExecutionInfo& output);
    static uint32_t active_count();

    // Retry only explicitly cancelled transactions. Successfully started
    // applications retain their exit status until their owner reaps them.
    static void poll();
};

}
#endif
