#ifndef YUANXIANGOS_BACKGROUND_JOBS_H
#define YUANXIANGOS_BACKGROUND_JOBS_H

#include "process.h"
#include "shell_pipeline.h"
#include "tty.h"

namespace YuanxiangOS::Shell {

class BackgroundJobs {
public:
    static constexpr uint32_t Capacity = 2;

private:
    struct Job {
        uint32_t handle = 0;
        UserABI::Process::LaunchInfo info{};
        bool output_done = false;
        bool error_done = false;
        bool releasing = false;
    };
    Job jobs_[Capacity]{};
public:
    bool active() const {
        for (const auto& job : jobs_) if (job.handle) return true;
        return false;
    }
    int32_t launch(const UserABI::Process::LaunchRequest& request) {
        Pipeline plan{};
        if (request.command[CommandLineCapacity] ||
            plan.parse(request.command) != PipelineResult::Ok || !plan.background)
            return UserABI::InvalidArgument;
        for (auto& job : jobs_) {
            if (job.handle) continue;
            const int32_t result = UserABI::Process::submit(request);
            if (result > 0) {
                job = {};
                job.handle = static_cast<uint32_t>(result);
            }
            return result;
        }
        return UserABI::Process::CapacityExceeded;
    }
    int32_t cancel(uint32_t handle) {
        for (const auto& job : jobs_)
            if (job.handle && job.handle == handle) return UserABI::Process::cancel(handle);
        return UserABI::Process::NotFound;
    }
    void release_all() {
        for (auto& job : jobs_) {
            if (job.handle) UserABI::Process::release(job.handle);
            job = {};
        }
    }
    // Sender receives a bounded binary chunk and identifies its job and stream.
    // A rejected chunk terminates the relationship rather than silently losing data.
    template<class Sender, class Completion>
    bool poll(Sender sender, Completion completion, uint32_t chunk_limit = UserABI::Tty::TransferCapacity) {
        namespace P = UserABI::Process;
        namespace T = UserABI::Tty;
        bool changed = false;
        for (auto& job : jobs_) {
            if (!job.handle) continue;
            const int32_t result = P::inspect(job.handle, job.info);
            if (result != 0) {
                if (result != P::NotFound) P::release(job.handle);
                job = {};
                changed = true;
                continue;
            }
            if (job.releasing) {
                P::release(job.handle);
                continue;
            }
            const auto drain = [&](uint32_t endpoint, bool& done, bool error_stream) {
                if (!endpoint || done) return true;
                uint8_t buffer[T::TransferCapacity]{};
           const uint32_t limit = chunk_limit && chunk_limit < sizeof(buffer) ? chunk_limit : sizeof(buffer);
                const int32_t n = T::read(endpoint, buffer, limit);
                if (n == UserABI::WouldBlock) return true;
                if (!n) { done = true; return true; }
                if (n < 0 || n > static_cast<int32_t>(sizeof(buffer))) return false;
                changed = true;
                return sender(job.handle, error_stream, buffer, static_cast<uint32_t>(n));
            };
            if (!drain(job.info.output, job.output_done, false) ||
                !drain(job.info.error, job.error_done, true)) {
                P::cancel(job.handle);
                P::release(job.handle);
                job.releasing = true;
                changed = true;
                continue;
            }
            if (job.info.state == P::Pending || job.info.state == P::Running) continue;
            if ((job.info.output && !job.output_done) || (job.info.error && !job.error_done)) continue;
            completion(job.handle, job.info);
            P::release(job.handle);
            job.releasing = true;
            changed = true;
        }
        return changed;
    }
    template<class Visitor>
    void visit(Visitor visitor) const {
        for (const auto& job : jobs_) if (job.handle) visitor(job.handle, job.info);
    }
};

}
#endif
