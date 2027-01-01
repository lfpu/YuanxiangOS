#ifndef YUANXIANGOS_PLATFORM_AP_STARTUP_SEQUENCE_H
#define YUANXIANGOS_PLATFORM_AP_STARTUP_SEQUENCE_H

#include "ap_startup_ipi.h"
#include "ap_startup_context.h"

namespace YuanxiangOS::Platform::ApStartup {

// Hardware-independent, one-shot startup sequence. The caller owns the
// published trampoline and private resources for the entire boot.
// Any uncertain delivery or handshake failure requires quarantine.
struct StartupOperations {
    bool (*send)(Ipi::Kind kind);
    bool (*delay)(uint32_t ticks);
    bool (*wait_parked)(uint32_t ticks);
    uint32_t (*stage)();
};

enum class SequenceResult : uint8_t {
    Rejected,
    InitFailed,
    InitDelayFailed,
    StartupFailed,
    StartupDelayFailed,
    HandshakeFailed,
    Parked
};

inline SequenceResult run_sequence(const StartupOperations& ops, bool published) {
    if (!published || !ops.send || !ops.delay || !ops.wait_parked || !ops.stage ||
        ops.stage() != static_cast<uint32_t>(StartupStage::Armed)) return SequenceResult::Rejected;
    if (!ops.send(Ipi::Kind::Init)) return SequenceResult::InitFailed;
    if (!ops.delay(Ipi::InitDelayTicks)) return SequenceResult::InitDelayFailed;
    if (!ops.send(Ipi::Kind::Sipi)) return SequenceResult::StartupFailed;
    if (!ops.delay(Ipi::StartupDelayTicks)) return SequenceResult::StartupDelayFailed;
    const uint32_t observed = ops.stage();
    if (observed == static_cast<uint32_t>(StartupStage::Failed) ||
        observed < static_cast<uint32_t>(StartupStage::Armed) ||
        observed > static_cast<uint32_t>(StartupStage::Parked)) return SequenceResult::HandshakeFailed;
    // No second SIPI in the initial experiment: never reset or restart a
    // processor that may already be executing its private boot context.
    if (!ops.wait_parked(Ipi::HandshakeTimeoutTicks) ||
        ops.stage() != static_cast<uint32_t>(StartupStage::Parked)) return SequenceResult::HandshakeFailed;
    return SequenceResult::Parked;
}

}
#endif
