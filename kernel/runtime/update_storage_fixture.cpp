#include "update_storage_fixture.h"
#include "../storage/update_slot_storage.h"
#include "../services/update_storage_boot_policy.h"
#include "../boot/boot_info.h"
#include "../port.h"
#include "update_vectors.h"

#if !defined(YUANXIANGOS_UPDATE_STORAGE_FIXTURE)
#error Dedicated update storage fixture required
#endif

namespace YuanxiangOS::Runtime::UpdateStorageFixture {
namespace {
namespace U = Services::Update;
namespace M = Security::Update;
namespace L = U::FixtureLayout;
namespace Policy = U::StorageBootPolicy;
namespace S = Storage;
namespace P = S::Persistent;
namespace B = S::BlockDevice;
namespace V = UpdateVectors;
using Mode = Policy::Mode;

P::Store store{};
U::Journal journal;
U::Transaction transaction;
S::UpdateSlotStorage::Backend backend;
uint8_t image[8193];
uint8_t observed[8193];
uint8_t sector[512];
uint8_t wire[U::StateBytes];

void log(const char* text) {
    while (*text) {
        unsigned spin = 0;
        while (!(inb(0x3fd) & 0x20u) && spin < 10000u) ++spin;
        if (spin == 10000u) return;
        outb(0x3f8, static_cast<uint8_t>(*text++));
    }
}

Mode requested() {
    const auto* info = Boot::info();
    if (!info || !(info->flags & (1u << 2)) || !info->cmdline) return Mode::Off;
    return Policy::parse(reinterpret_cast<const char*>(static_cast<uintptr_t>(info->cmdline)));
}

bool media_signature(S::DeviceId device) {
    return B::read(device, L::SignatureSector, 1, sector, sizeof(sector)) == S::Result::Ok &&
           L::valid_signature(sector, sizeof(sector));
}

bool initial_identity(S::DeviceId device, U::ImageIdentity& identity) {
    // Acceptance-only baseline payload: a fixed 512-byte confirmed image.
    // This is not an executable OS image or a production trust root.
    if (B::read(device, L::SlotAFirst, 1, sector, sizeof(sector)) != S::Result::Ok) return false;
    for (unsigned i = 0; i < sizeof(sector); ++i)
        if (sector[i] != uint8_t(i * 37u + 0x53u)) return false;
    identity.release = 41;
    return Security::Sha256::digest(sector, sizeof(sector), identity.digest);
}

bool verify_candidate(U::Slot slot, U::ImageIdentity& output) {
    output = {};
    if (!U::valid_slot(slot)) return false;
    const auto io = backend.interface();
    uint64_t offset = 0;
    while (offset < sizeof(observed)) {
        const uint32_t remaining = static_cast<uint32_t>(sizeof(observed) - offset);
        const uint32_t bytes = remaining > U::TransferBytes ? U::TransferBytes : remaining;
        if (!io.read(io.context, slot, offset, observed + offset, bytes)) return false;
        offset += bytes;
    }
    M::Manifest verified{};
    if (M::verify(V::ValidEnvelope, sizeof(V::ValidEnvelope), observed, sizeof(observed),
                  V::TrustedKey, sizeof(V::TrustedKey), M::verify_ed25519,
                  M::Purpose::System, 41, verified) != M::Result::Ok) return false;
    output = U::identity(verified);
    return true;
}

bool denied_write(S::DeviceId device, uint64_t lba) {
    return B::write(device, lba, 1, sector, sizeof(sector)) == S::Result::OutOfRange;
}

bool initialize(S::DeviceId device) {
    if (P::open(store, device, L::JournalFirst) != P::Status::Unformatted) return false;
    U::ImageIdentity confirmed{};
    if (!initial_identity(device, confirmed)) return false;
    if (!denied_write(device, L::SlotAFirst) || !denied_write(device, L::SlotBFirst) ||
        !denied_write(device, L::RecoveryFirst) || !denied_write(device, L::SignatureSector)) return false;
    const U::State state{1, U::Slot::A, U::Phase::Confirmed, 0, confirmed, {}};
    if (!U::encode_state(state, wire, sizeof(wire)) ||
        P::initialize_blank(store, device, L::JournalFirst) != P::Status::Ok ||
        P::commit(store, wire, sizeof(wire)) != P::Status::Ok) return false;
    log("[UPDATE-STORAGE-FIXTURE] INITIAL JOURNAL COMMITTED PASS\r\n");
    return true;
}

bool install(S::DeviceId device, const U::State& before) {
    if (before.phase != U::Phase::Confirmed || before.active != U::Slot::A ||
        before.confirmed.release != 41) return false;
    for (unsigned i = 0; i < sizeof(image); ++i)
        image[i] = uint8_t(i * 73u + (i >> 3u) * 19u + 7u);
    const auto io = backend.interface();
    if (transaction.start(journal, io, backend.generation(), V::ForeignEnvelope,
                          sizeof(V::ForeignEnvelope), image, sizeof(image), V::TrustedKey,
                          sizeof(V::TrustedKey)) != U::TransactionStatus::VerificationFailed) return false;
    U::State unchanged{};
    if (journal.snapshot(unchanged) != U::JournalStatus::Ok || unchanged.revision != before.revision) return false;
    if (!denied_write(device, L::SlotBFirst)) return false;
    log("[UPDATE-STORAGE-FIXTURE] FOREIGN SIGNATURE ZERO WRITE PASS\r\n");
    if (transaction.start(journal, io, backend.generation(), V::ValidEnvelope,
                          sizeof(V::ValidEnvelope), image, sizeof(image), V::TrustedKey,
                          sizeof(V::TrustedKey)) != U::TransactionStatus::Ok) return false;
    for (unsigned step = 0; step < 8; ++step) {
        if (transaction.step() != U::TransactionStatus::Ok) return false;
        if (!denied_write(device, L::SlotAFirst) || !denied_write(device, L::RecoveryFirst)) return false;
    }
    if (transaction.stage() != U::Transaction::Stage::Complete || !denied_write(device, L::SlotBFirst)) return false;
    U::State after{};
    U::ImageIdentity readback{};
    if (journal.snapshot(after) != U::JournalStatus::Ok || after.phase != U::Phase::Pending ||
        after.attempts != U::MaxTrialAttempts || after.revision != before.revision + 2 ||
        !verify_candidate(U::Slot::B, readback) || !U::same_identity(readback, after.candidate)) return false;
    log("[UPDATE-STORAGE-FIXTURE] REAL WRITE FLUSH READBACK PENDING PASS\r\n");
    return true;
}

bool test(Mode mode) {
    const auto device = S::VirtioBlk::device_id();
    S::DeviceInfo info{};
    if (!device || !B::inspect(device, info) || !info.online) return false;
    if (info.geometry.read_only && Policy::permits_write(mode)) {
        if (B::write(device, L::JournalFirst, 1, sector, sizeof(sector)) != S::Result::ReadOnly) return false;
        log("[UPDATE-STORAGE-FIXTURE] UNAUTHORIZED MEDIA WRITE DENIED PASS\r\n");
        return true;
    }
    if (info.geometry.sector_count != L::DiskSectors || !media_signature(device)) return false;
    if (mode == Mode::Initialize) return initialize(device);
    if (P::open(store, device, L::JournalFirst) != P::Status::Ok ||
        journal.bind(store) != U::JournalStatus::Ok || !backend.bind(device, journal)) return false;
    U::State before{};
    if (journal.snapshot(before) != U::JournalStatus::Ok) return false;
    if (mode == Mode::Install) return install(device, before);
    if (mode == Mode::Trial) {
        U::ImageIdentity verified{};
        U::BootDecision decision{};
        const auto target = U::inactive(before.active);
        if (!verify_candidate(target, verified) || !U::same_identity(verified, before.candidate)) return false;
        if (!before.attempts) {
            if (journal.trial(verified, decision) != U::JournalStatus::InvalidState ||
                decision.target != U::BootTarget::Halt) return false;
            log("[UPDATE-STORAGE-FIXTURE] TRIAL LIMIT DENIED PASS\r\n");
            return true;
        }
        if (journal.trial(verified, decision) != U::JournalStatus::Ok ||
            decision.target != U::BootTarget::Candidate || decision.slot != target) return false;
        log("[UPDATE-STORAGE-FIXTURE] DURABLE TRIAL DECISION PASS\r\n");
        return true;
    }
    // Deliberately no confirmation based solely on a boot command line.
    // Actual execution identity and health evidence must precede confirmation.
    if (mode == Mode::Confirm) return false;
    if (mode == Mode::Rollback) {
        U::ImageIdentity previous{};
        if (!initial_identity(device, previous) || !U::same_identity(previous, before.confirmed) ||
            before.active != U::Slot::A || before.phase != U::Phase::Trial || before.attempts != 0 ||
            journal.rollback() != U::JournalStatus::Ok) return false;
        log("[UPDATE-STORAGE-FIXTURE] DURABLE ROLLBACK STATE PASS\r\n");
        return true;
    }
    if (mode == Mode::Verify) {
        U::ImageIdentity previous{};
        if (!info.geometry.read_only || before.phase != U::Phase::Confirmed || before.active != U::Slot::A ||
            !initial_identity(device, previous) || !U::same_identity(previous, before.confirmed) ||
            B::write(device, L::JournalFirst, 1, sector, sizeof(sector)) != S::Result::ReadOnly) return false;
        log("[UPDATE-STORAGE-FIXTURE] READ ONLY CONFIRMED STATE PASS\r\n");
        return true;
    }
    return false;
}
}

void run() {
    const auto mode = requested();
    if (mode == Mode::Off || mode == Mode::Invalid) {
        log("[UPDATE-STORAGE-FIXTURE] BOOT POLICY REJECTED\r\n");
        return;
    }
    log("[UPDATE-STORAGE-FIXTURE] START\r\n");
    const bool passed = test(mode);
    transaction.detach();
    backend.unbind();
    journal.unbind();
    P::close(store);
    log(passed ? "[UPDATE-STORAGE-FIXTURE] PASS\r\n" : "[UPDATE-STORAGE-FIXTURE] FAIL\r\n");
}
}
