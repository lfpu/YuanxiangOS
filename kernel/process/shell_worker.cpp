#include "../loader/supervised_manifest.h"
#include "shell_worker.h"
#include "process.h"
#include "execution_manager.h"
#include "capabilities.h"
#if defined(YUANXIANGOS_USE_LWIP)
#include "../net/lwip_port/ssh_service_manager.h"
#endif
#include "tty.h"
#include "../fs.h"
#include "../security/sha256.h"
#include "shell_worker_digest.h"
#include "../../sdk/include/yuanxiangos/tty.h"

namespace YuanxiangOS::Process::ShellWorker {
namespace {
namespace A = YuanxiangOS::UserABI;
struct Worker {
    uint32_t owner;
    uint32_t pid;
    Tty::Endpoint master;
};
Worker workers[MaxWorkers]{};
uint64_t started = 0;
uint64_t reclaimed = 0;

bool alive(uint32_t pid) {
    ProcessInfo info{};
    return pid && Manager::inspect(pid, info) && info.state != State::Empty &&
        info.state != State::Exited && info.state != State::Faulted;
}

bool reclaim(Worker& worker) {
    ProcessInfo info{};
    if (Manager::inspect(worker.pid, info)) {
        if (!Manager::terminate(worker.pid, 0) || !ExecutionManager::reap(worker.pid)) return false;
    }
    worker = {};
    if (reclaimed != UINT64_MAX) ++reclaimed;
    return true;
}
}

void poll() {
    if (Manager::current_pid()) return;
    for (auto& worker : workers) {
        if (!worker.pid) continue;
        Tty::EndpointInfo endpoint{};
        const bool frontend_alive = alive(worker.owner) &&
            Tty::inspect(worker.owner, worker.master, endpoint) == Tty::Result::Ok;
        if (!frontend_alive) {
            Tty::close(worker.owner, worker.master);
            reclaim(worker);
        } else if (!alive(worker.pid)) {
            // Preserve the frontend endpoint and unread output until the
            // frontend explicitly closes it. Worker pages can be reclaimed.
            reclaim(worker);
        }
    }
}

bool verify_image(const void* image, uint32_t bytes) {
    namespace Identity = YuanxiangOS::Security::TrustedApp;
    using Hash = YuanxiangOS::Security::Sha256;
    uint8_t actual[Hash::DigestBytes]{};
    return image && bytes == Identity::ShellWorkerBytes &&
        Hash::digest(image, bytes, actual) &&
        Hash::equal(actual, Identity::ShellWorkerDigest);
}

int32_t start(uint32_t owner) {
    if (Manager::current_pid() || !alive(owner)) return A::PermissionDenied;
    poll();
    Worker* available = nullptr;
    for (auto& worker : workers) {
        if (worker.pid && worker.owner == owner) return A::Tty::Busy;
        if (!worker.pid && !available) available = &worker;
    }
    if (!available) return A::Tty::CapacityExceeded;
    FS::Handle file{};
    if (!FS::open("/Applications/ShellWorker.xap", &file) || !file.entry ||
        !file.entry->data || !file.entry->size) return -2;
    // Filename alone is not sufficient authority to launch an internal
    // executable. Verify the immutable boot module against the build digest.
    if (!verify_image(file.entry->data, file.entry->size) ||
        !Loader::validate_supervised_manifest(file.entry->data, file.entry->size,
            110u, UserABI::ApplicationType::Internal)) return A::PermissionDenied;
    uint32_t pid = 0;
    if (ExecutionManager::prepare_supervised(*file.entry, 110u,
            UserABI::ApplicationType::Internal, pid) != Result::Ok) return -12;
    // Register immediately so even a failed teardown remains tracked.
    *available = {owner, pid, Tty::InvalidEndpoint};
    Tty::Endpoint master = 0, slave = 0;
    const auto status = Tty::create(owner, pid, master, slave);
    if (status != Tty::Result::Ok) {
        reclaim(*available);
        return A::Tty::CapacityExceeded;
    }
    available->master = master;
    if (!Manager::configure_tty_endpoint(pid, slave) ||
        Manager::has_capabilities(pid, Capability::ServiceInspect) ||
        Manager::has_capabilities(pid, Capability::ServiceControl) ||
        Manager::has_capabilities(pid, Capability::LogInspect) ||
        !Manager::grant_capabilities(pid, Capability::CliApplicationLaunch
#if defined(YUANXIANGOS_USE_LWIP)
            | Net::SSHService::remote_management_capabilities(owner)
#endif
        ) ||
        !ExecutionManager::commit(pid)) {
        Tty::close(owner, master);
        reclaim(*available);
        return A::PermissionDenied;
    }
    if (started != UINT64_MAX) ++started;
    return static_cast<int32_t>(master);
}

Statistics statistics() {
    Statistics result{};
    result.started = started;
    result.reclaimed = reclaimed;
    for (const auto& worker : workers) if (worker.pid) ++result.active;
    return result;
}

} // namespace YuanxiangOS::Process::ShellWorker
