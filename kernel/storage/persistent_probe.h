#ifndef YUANXIANGOS_PERSISTENT_PROBE_H
#define YUANXIANGOS_PERSISTENT_PROBE_H

#if defined(YUANXIANGOS_BLOCK_WRITE_FIXTURE)
#include "persistent_store.h"
#include "persistent_files_probe.h"
#include "../services/persistent_state_probe.h"
#include "block_write_policy.h"
#include "virtio_blk.h"
#include "../boot/boot_info.h"
#include "../services/serial_management_policy.h"
#include "../port.h"

namespace YuanxiangOS::Storage::PersistentProbe {
namespace {
namespace P = Persistent;
namespace W = WritePolicy;
namespace Policy = Services::SerialPolicy;

P::Store store{};
uint8_t payload[P::MaxPayloadBytes];
uint8_t output[P::MaxPayloadBytes];

enum class Mode { Off, Initialize, Update, Verify, Interrupt1, Interrupt2, Interrupt3, VerifyPrevious, FilesInitialize, FilesUpdate, FilesVerify, StateInitialize, StateUpdate, StateVerify, Invalid };

Mode requested() {
    const auto* boot = Boot::info();
    if (!boot || !(boot->flags & (1u << 2)) || !boot->cmdline) return Mode::Off;
    const char* text = reinterpret_cast<const char*>(static_cast<uintptr_t>(boot->cmdline));
    const char* cursor = text;
    Mode mode = Mode::Off;
    while (*cursor) {
        while (Policy::whitespace(*cursor)) ++cursor;
        if (!*cursor) break;
        const char* begin = cursor;
        while (*cursor && !Policy::whitespace(*cursor)) ++cursor;
        if (!Policy::prefix(begin, cursor, "yuanxiangos.persistent_probe")) continue;
        if (mode != Mode::Off) return Mode::Invalid;
        if (Policy::equals(begin, cursor, "yuanxiangos.persistent_probe=initialize")) mode = Mode::Initialize;
        else if (Policy::equals(begin, cursor, "yuanxiangos.persistent_probe=update")) mode = Mode::Update;
        else if (Policy::equals(begin, cursor, "yuanxiangos.persistent_probe=verify")) mode = Mode::Verify;
        else if (Policy::equals(begin, cursor, "yuanxiangos.persistent_probe=interrupt1")) mode = Mode::Interrupt1;
        else if (Policy::equals(begin, cursor, "yuanxiangos.persistent_probe=interrupt2")) mode = Mode::Interrupt2;
        else if (Policy::equals(begin, cursor, "yuanxiangos.persistent_probe=interrupt3")) mode = Mode::Interrupt3;
        else if (Policy::equals(begin, cursor, "yuanxiangos.persistent_probe=verify-previous")) mode = Mode::VerifyPrevious;
        else if (Policy::equals(begin, cursor, "yuanxiangos.persistent_probe=files-initialize")) mode = Mode::FilesInitialize;
        else if (Policy::equals(begin, cursor, "yuanxiangos.persistent_probe=files-update")) mode = Mode::FilesUpdate;
        else if (Policy::equals(begin, cursor, "yuanxiangos.persistent_probe=files-verify")) mode = Mode::FilesVerify;
        else if (Policy::equals(begin, cursor, "yuanxiangos.persistent_probe=state-initialize")) mode = Mode::StateInitialize;
        else if (Policy::equals(begin, cursor, "yuanxiangos.persistent_probe=state-update")) mode = Mode::StateUpdate;
        else if (Policy::equals(begin, cursor, "yuanxiangos.persistent_probe=state-verify")) mode = Mode::StateVerify;
        else return Mode::Invalid;
    }
    if (mode != Mode::Off && !W::requested(text)) return Mode::Invalid;
    return mode;
}

void log(const char* text) {
    while (*text) {
        unsigned spin = 0;
        while (!(inb(0x3fd) & 0x20u) && spin < 10000u) ++spin;
        if (spin == 10000u) return;
        outb(0x3f8, static_cast<uint8_t>(*text++));
    }
}

constexpr uint8_t pattern(uint32_t offset, bool updated) {
    const auto value = static_cast<uint8_t>(offset * 29u + (offset >> 8u) * 17u + 0x53u);
    return updated ? static_cast<uint8_t>(value ^ 0xffu) : value;
}

bool verify_payload(bool updated) {
    uint32_t transferred = 0;
    if (P::read(store, 0, output, sizeof(output), transferred) != P::Status::Ok ||
        transferred != sizeof(output)) return false;
    for (uint32_t i = 0; i < transferred; ++i)
        if (output[i] != pattern(i, updated)) return false;
    return true;
}

bool write_payload(bool updated) {
    for (uint32_t i = 0; i < sizeof(payload); ++i) payload[i] = pattern(i, updated);
    return P::commit(store, payload, sizeof(payload)) == P::Status::Ok && verify_payload(updated);
}

uint32_t interrupt_barrier = 0;

void interrupt_after_flush(uint32_t barrier, uint64_t sequence) {
    if (sequence != 3 || barrier != interrupt_barrier) return;
    // No further guest execution or disk writes after the interruption marker.
    asm volatile("cli" ::: "memory");
    switch (barrier) {
        case 1: log("[PERSISTENT-PROBE] INTERRUPT AFTER BARRIER 1\r\n"); break;
        case 2: log("[PERSISTENT-PROBE] INTERRUPT AFTER BARRIER 2\r\n"); break;
        case 3: log("[PERSISTENT-PROBE] INTERRUPT AFTER BARRIER 3\r\n"); break;
        default: return;
    }
    for (;;) asm volatile("hlt" ::: "memory");
}

bool test(Mode mode) {
    const auto device = VirtioBlk::device_id();
    DeviceInfo info{};
    if (!device || !BlockDevice::inspect(device, info) || !info.online) return false;
    constexpr uint64_t first = W::FirstWritableSector;
    if (info.geometry.read_only) {
        const auto opened = P::open(store, device, first);
        if (opened != P::Status::Unformatted && opened != P::Status::Unsupported) {
            P::close(store);
            return false;
        }
        const auto initialized = P::initialize_blank(store, device, first);
        P::close(store);
        if (initialized != P::Status::ReadOnly && initialized != P::Status::Unsupported) return false;
        log("[PERSISTENT-PROBE] WRITE AUTHORIZATION REJECTED PASS\r\n");
        return true;
    }
    if (!info.geometry.flush_supported || info.geometry.sector_count != W::FixtureSectors) return false;
    auto status = P::open(store, device, first);
    if (mode == Mode::Initialize) {
        if (status != P::Status::Unformatted) return false;
        if (P::initialize_blank(store, device, first) != P::Status::Ok ||
            store.sequence != 1 || store.length != 0) return false;
        if (!write_payload(false) || store.sequence != 2 || store.active_slot != 1) return false;
        log("[PERSISTENT-PROBE] INITIAL TRANSACTION FLUSH PASS\r\n");
    } else if (mode == Mode::Update) {
        if (status != P::Status::Ok || store.sequence != 2 || !verify_payload(false)) return false;
        log("[PERSISTENT-PROBE] PREVIOUS TRANSACTION RECOVERED PASS\r\n");
        if (!write_payload(true) || store.sequence != 3 || store.active_slot != 0) return false;
        log("[PERSISTENT-PROBE] UPDATED TRANSACTION FLUSH PASS\r\n");
    } else if (mode == Mode::Interrupt1 || mode == Mode::Interrupt2 || mode == Mode::Interrupt3) {
        if (status != P::Status::Ok || store.sequence != 2 || store.active_slot != 1 || !verify_payload(false)) return false;
        log("[PERSISTENT-PROBE] PREVIOUS TRANSACTION RECOVERED PASS\r\n");
        interrupt_barrier = mode == Mode::Interrupt1 ? 1u : (mode == Mode::Interrupt2 ? 2u : 3u);
        P::set_barrier_hook(interrupt_after_flush);
        write_payload(true);
        P::set_barrier_hook(nullptr);
        interrupt_barrier = 0;
        // Returning from the commit is a failed interruption test.
        return false;
    } else if (mode == Mode::VerifyPrevious) {
        if (status != P::Status::Ok || store.sequence != 2 || store.active_slot != 1 || !verify_payload(false)) return false;
        log("[PERSISTENT-PROBE] INTERRUPTED TRANSACTION PREVIOUS PAYLOAD RECOVERED PASS\r\n");
        return true;
    } else if (mode == Mode::Verify) {
        if (status != P::Status::Ok || store.sequence != 3 || store.active_slot != 0 ||
            !verify_payload(true)) return false;
        log("[PERSISTENT-PROBE] UPDATED TRANSACTION RECOVERED PASS\r\n");
        return true;
    } else return false;

    const auto sequence = store.sequence;
    const auto generation = store.generation;
    if (!VirtioBlk::stop() || !VirtioBlk::initialize() || VirtioBlk::device_id() != device) return false;
    uint32_t transferred = 99;
    if (P::read(store, 0, output, sizeof(output), transferred) != P::Status::DeviceFailed || transferred) return false;
    if (P::commit(store, payload, sizeof(payload)) != P::Status::RecoveryRequired) return false;
    if (P::open(store, device, first) != P::Status::Ok || store.sequence != sequence ||
        store.generation == generation || !verify_payload(mode == Mode::Update)) return false;
    log("[PERSISTENT-PROBE] REAL RESET REATTACH RECOVERY PASS\r\n");
    return true;
}

} // namespace

// Return true when this diagnostic owns the reserved write region. Never run
// the original raw block-write probe on the same medium in this boot.
inline bool run_if_requested() {
    const auto mode = requested();
    if (mode == Mode::Off) return false;
    if (mode == Mode::Invalid) {
        log("[PERSISTENT-PROBE] POLICY REJECTED\r\n");
        return true;
    }
    if (mode == Mode::StateInitialize || mode == Mode::StateUpdate || mode == Mode::StateVerify) {
        Services::PersistentStateProbe::run(mode == Mode::StateInitialize ? 1u :
                                           (mode == Mode::StateUpdate ? 2u : 3u));
        return true;
    }
    if (mode == Mode::FilesInitialize || mode == Mode::FilesUpdate || mode == Mode::FilesVerify) {
        PersistentFilesProbe::run(mode == Mode::FilesInitialize ? 1u :
                                  (mode == Mode::FilesUpdate ? 2u : 3u));
        return true;
    }
    log("[PERSISTENT-PROBE] START\r\n");
    const bool passed = test(mode);
    P::close(store);
    log(passed ? "[PERSISTENT-PROBE] PASS\r\n" : "[PERSISTENT-PROBE] TEST FAILED\r\n");
    return true;
}

} // namespace YuanxiangOS::Storage::PersistentProbe
#endif
#endif
