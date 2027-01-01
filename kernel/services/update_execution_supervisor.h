#ifndef YUANXIANGOS_UPDATE_EXECUTION_SUPERVISOR_H
#define YUANXIANGOS_UPDATE_EXECUTION_SUPERVISOR_H

#if defined(YUANXIANGOS_UPDATE_EXECUTION_FIXTURE)
#include "update_journal.h"
#include "../security/update_ed25519.h"
#include "../process/process.h"
#include "../process/capabilities.h"
#include "../memory/physical_memory.h"
#include "../loader/supervised_manifest.h"

namespace YuanxiangOS::Services::Update {

// Fixture-only execution proof. This is not an OS boot attestation or
// general production health check. All calls are serialized on the BSP.
class ExecutionSupervisor {
public:
    enum class Outcome : uint8_t { Idle, Running, Passed, Failed };
    ExecutionSupervisor() = default;
    ExecutionSupervisor(const ExecutionSupervisor&) = delete;
    ExecutionSupervisor& operator=(const ExecutionSupervisor&) = delete;

    bool start(Journal& journal, const BootDecision& decision,
               const uint8_t* envelope, uint32_t envelope_bytes,
               const uint8_t* image, uint32_t image_bytes,
               const uint8_t* key, uint32_t key_bytes,
               uint32_t expected_exit) {
        if (outcome_ != Outcome::Idle || !image || !image_bytes ||
            image_bytes > 65536 || !expected_exit) return false;
        State state{};
        if (journal.snapshot(state) != JournalStatus::Ok ||
            state.revision != decision.revision) return false;
        Manifest::Purpose purpose = Manifest::Purpose::System;
        if (decision.target == BootTarget::Candidate) {
            if (state.phase != Phase::Trial || decision.slot != inactive(state.active) ||
                !same_identity(decision.identity, state.candidate)) return false;
        } else if (decision.target == BootTarget::Confirmed) {
            if (decision.slot != state.active || !same_identity(decision.identity, state.confirmed))
                return false;
        } else if (decision.target == BootTarget::Recovery) {
            if (decision.slot != Slot::None || decision.identity.release < state.confirmed.release)
                return false;
            purpose = Manifest::Purpose::Recovery;
        } else return false;
        Manifest::Manifest verified{};
        if (!decision.identity.release ||
            Manifest::verify(envelope, envelope_bytes, image, image_bytes, key, key_bytes,
                             Manifest::verify_ed25519, purpose, decision.identity.release - 1,
                             verified) != Manifest::Result::Ok ||
            !same_identity(identity(verified), decision.identity)) return false;
        if (!Loader::validate_supervised_manifest(image, image_bytes,
                209u, UserABI::ApplicationType::Diagnostic)) return false;
        baseline_ = Memory::PhysicalMemory::stats();
        pid_ = Process::Manager::create_elf_process(image, image_bytes);
        if (!pid_) return false;
        journal_ = &journal;
        decision_ = decision;
        expected_exit_ = expected_exit;
        started_ = Process::Manager::ticks();
        outcome_ = Outcome::Running;
        if (Process::Manager::has_capabilities(pid_, Process::Capability::ServiceInspect) ||
            Process::Manager::has_capabilities(pid_, Process::Capability::ServiceControl)) {
            finish(false);
            return false;
        }
        return true;
    }

    Outcome poll() {
        if (outcome_ != Outcome::Running) return outcome_;
        Process::ProcessInfo info{};
        if (!Process::Manager::inspect(pid_, info)) return finish(false);
        State state{};
        if (!journal_ || journal_->snapshot(state) != JournalStatus::Ok ||
            state.revision != decision_.revision) return finish(false);
        if (info.state == Process::State::Exited)
            return finish(info.exit_code == expected_exit_ && info.dispatches != 0);
        if (info.state == Process::State::Faulted ||
            Process::Manager::ticks() - started_ >= 500u) return finish(false);
        return outcome_;
    }

    // Confirmation is deliberately separate from process execution. Only a
    // successfully completed candidate proof may publish a new active slot.
    bool confirm_candidate() {
        if (outcome_ != Outcome::Passed || decision_.target != BootTarget::Candidate ||
            !journal_ || confirmed_) return false;
        if (journal_->confirm_boot(decision_.slot, decision_.revision,
                                   decision_.identity, true) != JournalStatus::Ok) return false;
        confirmed_ = true;
        return true;
    }

    bool reset() {
        if (outcome_ == Outcome::Running || pid_) return false;
        journal_ = nullptr;
        decision_ = {};
        expected_exit_ = started_ = 0;
        baseline_ = {};
        confirmed_ = false;
        outcome_ = Outcome::Idle;
        return true;
    }

private:
    Outcome finish(bool success) {
        Process::ProcessInfo info{};
        if (!pid_ || !Process::Manager::inspect(pid_, info)) {
            outcome_ = Outcome::Failed;
            return outcome_;
        }
        if (info.state != Process::State::Exited && info.state != Process::State::Faulted) {
            success = false;
            if (!Process::Manager::terminate(pid_, 0xffffffffu)) {
                outcome_ = Outcome::Failed;
                return outcome_;
            }
        }
        if (!Process::Manager::reap(pid_) || Process::Manager::inspect(pid_, info)) {
            outcome_ = Outcome::Failed;
            return outcome_;
        }
        pid_ = 0;
        const auto after = Memory::PhysicalMemory::stats();
        if (after.allocated_pages != baseline_.allocated_pages || after.free_pages != baseline_.free_pages)
            success = false;
        outcome_ = success ? Outcome::Passed : Outcome::Failed;
        return outcome_;
    }

    Journal* journal_ = nullptr;
    BootDecision decision_{};
    Memory::PhysicalMemoryStats baseline_{};
    uint32_t pid_ = 0;
    uint32_t expected_exit_ = 0;
    uint32_t started_ = 0;
    bool confirmed_ = false;
    Outcome outcome_ = Outcome::Idle;
};

}
#endif
#endif
