#include "update_execution_fixture.h"
#include "../storage/update_slot_storage.h"
#include "../services/update_execution_supervisor.h"
#include "../services/update_execution_boot_policy.h"
#include "../boot/boot_info.h"
#include "../port.h"
#include "update_execution_data.h"

#if !defined(YUANXIANGOS_UPDATE_EXECUTION_FIXTURE)
#error Isolated executable update fixture required
#endif

namespace YuanxiangOS::Runtime::UpdateExecutionFixture {
namespace {
namespace U = Services::Update;
namespace M = Security::Update;
namespace L = U::FixtureLayout;
namespace E = U::ExecutionBootPolicy;
namespace D = UpdateExecutionData;
namespace S = Storage;
namespace P = S::Persistent;
namespace B = S::BlockDevice;
using Mode = E::Mode;
using Outcome = U::ExecutionSupervisor::Outcome;

P::Store store{};
U::Journal journal;
U::Transaction transaction;
U::ExecutionSupervisor supervisor;
S::UpdateSlotStorage::Backend backend;
alignas(8) uint8_t image[65536];
uint8_t sector[4096];
uint8_t wire[U::StateBytes];
S::DeviceId device = 0;
S::MediaGeneration generation = 0;
Mode mode = Mode::Off;
bool started = false;
bool finished = false;
bool installing = false;

void log(const char* text) {
    while (*text) {
        unsigned spin = 0;
        while (!(inb(0x3fd) & 0x20u) && spin < 10000u) ++spin;
        if (spin == 10000u) return;
        outb(0x3f8, static_cast<uint8_t>(*text++));
    }
}

void finish(bool ok) {
    transaction.detach();
    backend.unbind();
    if (!supervisor.reset()) {
        // Keep the journal alive if process cleanup could not be proven.
        log("[UPDATE-EXECUTION-FIXTURE] FAIL RESOURCE RETAINED\r\n");
        finished = true;
        return;
    }
    journal.unbind();
    P::close(store);
    for (auto& byte : image) byte = 0;
    for (auto& byte : sector) byte = 0;
    finished = true;
    log(ok ? "[UPDATE-EXECUTION-FIXTURE] PASS\r\n" : "[UPDATE-EXECUTION-FIXTURE] FAIL\r\n");
}

Mode requested() {
    const auto* info = Boot::info();
    if (!info || !(info->flags & (1u << 2)) || !info->cmdline) return Mode::Off;
    return E::parse(reinterpret_cast<const char*>(static_cast<uintptr_t>(info->cmdline)));
}

bool verify_at(uint64_t first, const uint8_t* envelope, uint32_t bytes,
               M::Purpose purpose, uint64_t floor, U::ImageIdentity& identity) {
    identity = {};
    if (!bytes || bytes > sizeof(image)) return false;
    uint32_t offset = 0;
    while (offset < bytes) {
        if (!B::media_current(device, generation)) return false;
        const uint32_t remaining = bytes - offset;
        const uint32_t count = remaining > sizeof(sector) ? sizeof(sector) : remaining;
        const uint32_t sectors = (count + L::SectorBytes - 1) / L::SectorBytes;
        if (B::read(device, first + offset / L::SectorBytes, sectors, sector, sizeof(sector)) != S::Result::Ok)
            return false;
        for (uint32_t i = 0; i < count; ++i) image[offset + i] = sector[i];
        offset += count;
    }
    M::Manifest verified{};
    if (!B::media_current(device, generation) ||
        M::verify(envelope, M::EnvelopeBytes, image, bytes, D::TrustedKey, sizeof(D::TrustedKey),
                  M::verify_ed25519, purpose, floor, verified) != M::Result::Ok) return false;
    identity = U::identity(verified);
    return true;
}

bool launch(const U::BootDecision& decision, const uint8_t* envelope, uint32_t bytes, uint32_t code) {
    return supervisor.start(journal, decision, envelope, M::EnvelopeBytes, image, bytes,
                            D::TrustedKey, sizeof(D::TrustedKey), code);
}

bool begin() {
    mode = requested();
    if (mode == Mode::Off || mode == Mode::Invalid) return false;
    device = S::VirtioBlk::device_id();
    S::DeviceInfo info{};
    if (!device || !B::inspect(device, info) || !info.online ||
        info.geometry.sector_count != L::DiskSectors || info.geometry.sector_bytes != L::SectorBytes)
        return false;
    generation = info.generation;
    if (B::read(device, L::SignatureSector, 1, sector, sizeof(sector)) != S::Result::Ok ||
        !L::valid_signature(sector, L::SectorBytes)) return false;
    if (info.geometry.read_only == U::StorageBootPolicy::permits_write(E::storage_mode(mode)))
        return false;
    if (mode == Mode::Initialize) {
        U::ImageIdentity confirmed{};
        if (!verify_at(L::SlotAFirst, D::ConfirmedEnvelope, D::ConfirmedBytes, M::Purpose::System, 40, confirmed) ||
            confirmed.release != 41 || P::open(store, device, L::JournalFirst) != P::Status::Unformatted)
            return false;
        const U::State initial{1, U::Slot::A, U::Phase::Confirmed, 0, confirmed, {}};
        if (!U::encode_state(initial, wire, sizeof(wire)) ||
            P::initialize_blank(store, device, L::JournalFirst) != P::Status::Ok ||
            P::commit(store, wire, sizeof(wire)) != P::Status::Ok) return false;
        log("[UPDATE-EXECUTION-FIXTURE] SIGNED BASELINE INITIALIZED PASS\r\n");
        finish(true);
        return true;
    }
    if (P::open(store, device, L::JournalFirst) != P::Status::Ok ||
        journal.bind(store) != U::JournalStatus::Ok || !backend.bind(device, journal)) return false;
    U::State state{};
    if (journal.snapshot(state) != U::JournalStatus::Ok) return false;
    if (mode == Mode::Install) {
        if (state.phase != U::Phase::Confirmed || state.active != U::Slot::A || state.confirmed.release != 41)
            return false;
        U::ImageIdentity confirmed{};
        if (!verify_at(L::SlotAFirst, D::ConfirmedEnvelope, D::ConfirmedBytes, M::Purpose::System, 40, confirmed) ||
            !U::same_identity(confirmed, state.confirmed)) return false;
        if (transaction.start(journal, backend.interface(), backend.generation(), D::CandidateEnvelope,
                              sizeof(D::CandidateEnvelope), D::CandidateImage, sizeof(D::CandidateImage),
                              D::TrustedKey, sizeof(D::TrustedKey)) != U::TransactionStatus::Ok) return false;
        installing = true;
        return true;
    }
    if (mode == Mode::Trial || mode == Mode::Confirm) {
        if (state.active != U::Slot::A || (state.phase != U::Phase::Pending && state.phase != U::Phase::Trial))
            return false;
        U::ImageIdentity verified{};
        if (!verify_at(L::SlotBFirst, D::CandidateEnvelope, D::CandidateBytes, M::Purpose::System, 41, verified) ||
            !U::same_identity(verified, state.candidate)) return false;
        U::BootDecision decision{};
        if (!state.attempts) {
            if (journal.trial(verified, decision) != U::JournalStatus::InvalidState ||
                decision.target != U::BootTarget::Halt) return false;
            log("[UPDATE-EXECUTION-FIXTURE] EXHAUSTED EXECUTION DENIED PASS\r\n");
            finish(true);
            return true;
        }
        if (journal.trial(verified, decision) != U::JournalStatus::Ok) return false;
        log("[UPDATE-EXECUTION-FIXTURE] ATTEMPT DURABLE BEFORE EXECUTION PASS\r\n");
        return launch(decision, D::CandidateEnvelope, D::CandidateBytes, 0x7402);
    }
    if (mode == Mode::Fallback) {
        if (state.phase != U::Phase::Trial || state.attempts || state.active != U::Slot::A) return false;
        U::ImageIdentity verified{};
        if (!verify_at(L::SlotAFirst, D::ConfirmedEnvelope, D::ConfirmedBytes, M::Purpose::System, 40, verified) ||
            !U::same_identity(verified, state.confirmed) || journal.rollback() != U::JournalStatus::Ok ||
            journal.snapshot(state) != U::JournalStatus::Ok) return false;
        return launch(U::fallback(state, verified, nullptr), D::ConfirmedEnvelope, D::ConfirmedBytes, 0x7401);
    }
    if (mode == Mode::Verify || mode == Mode::Recover) {
        if (state.phase != U::Phase::Confirmed) return false;
        U::ImageIdentity verified{};
        const bool is_a = state.active == U::Slot::A;
        const auto* envelope = is_a ? D::ConfirmedEnvelope : D::CandidateEnvelope;
        const auto bytes = is_a ? D::ConfirmedBytes : D::CandidateBytes;
        const auto first = is_a ? L::SlotAFirst : L::SlotBFirst;
        const bool good = verify_at(first, envelope, bytes, M::Purpose::System,
                                    state.confirmed.release - 1, verified) && U::same_identity(verified, state.confirmed);
        if (mode == Mode::Verify)
            return good && launch(U::fallback(state, verified, nullptr), envelope, bytes, is_a ? 0x7401 : 0x7402);
        // Recovery must not bypass a still-valid confirmed executable.
        if (good) return false;
        U::ImageIdentity recovery{};
        if (!verify_at(L::RecoveryFirst, D::RecoveryEnvelope, D::RecoveryBytes, M::Purpose::Recovery,
                       state.confirmed.release - 1, recovery)) return false;
        M::Manifest decoded{};
        if (M::decode(D::RecoveryEnvelope, M::ManifestBytes, decoded) != M::Result::Ok) return false;
        return launch(U::fallback(state, {}, &decoded), D::RecoveryEnvelope, D::RecoveryBytes, 0x7403);
    }
    return false;
}
}

void poll() {
    if (finished) return;
    if (!started) {
        started = true;
        log("[UPDATE-EXECUTION-FIXTURE] START\r\n");
        if (!begin()) finish(false);
        return;
    }
    if (installing) {
        if (transaction.step() != U::TransactionStatus::Ok) { finish(false); return; }
        if (transaction.stage() == U::Transaction::Stage::Complete) {
            log("[UPDATE-EXECUTION-FIXTURE] SIGNED ELF INSTALLED PASS\r\n");
            finish(true);
        }
        return;
    }
    const auto outcome = supervisor.poll();
    if (outcome == Outcome::Running) return;
    if (outcome != Outcome::Passed) { finish(false); return; }
    if (mode == Mode::Confirm && !supervisor.confirm_candidate()) { finish(false); return; }
    // Trial mode must leave the successful attempt unconfirmed.
    log("[UPDATE-EXECUTION-FIXTURE] DISPATCH EXIT REAP PMM PASS\r\n");
    if (mode == Mode::Confirm) log("[UPDATE-EXECUTION-FIXTURE] EXECUTED CANDIDATE CONFIRMED PASS\r\n");
    finish(true);
}
}
