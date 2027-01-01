#ifndef YUANXIANGOS_UPDATE_EXECUTION_BOOT_POLICY_H
#define YUANXIANGOS_UPDATE_EXECUTION_BOOT_POLICY_H

#include "update_storage_boot_policy.h"

namespace YuanxiangOS::Services::Update::ExecutionBootPolicy {

namespace P = StorageBootPolicy;

enum class Mode : uint8_t { Off, Initialize, Install, Trial, Confirm, Fallback, Recover, Verify, Invalid };

constexpr Mode parse(const char* text) {
    if (!text) return Mode::Off;
    Mode result = Mode::Off;
    bool seen = false;
    bool conflict = false;
    while (*text) {
        while (P::whitespace(*text)) ++text;
        const char* begin = text;
        while (*text && !P::whitespace(*text)) ++text;
        const char* end = text;
        if (P::prefix(begin, end, "yuanxiangos.update_storage") ||
            P::prefix(begin, end, "yuanxiangos.block_write") ||
            P::prefix(begin, end, "yuanxiangos.block_probe") ||
            P::prefix(begin, end, "yuanxiangos.persistent_probe") ||
            P::prefix(begin, end, "yuanxiangos.storage_removal") ||
            P::prefix(begin, end, "yuanxiangos.serial_management=local")) conflict = true;
        if (!P::prefix(begin, end, "yuanxiangos.update_execution")) continue;
        if (seen) return Mode::Invalid;
        seen = true;
        if (P::equals(begin, end, "yuanxiangos.update_execution=initialize")) result = Mode::Initialize;
        else if (P::equals(begin, end, "yuanxiangos.update_execution=install")) result = Mode::Install;
        else if (P::equals(begin, end, "yuanxiangos.update_execution=trial")) result = Mode::Trial;
        else if (P::equals(begin, end, "yuanxiangos.update_execution=confirm")) result = Mode::Confirm;
        else if (P::equals(begin, end, "yuanxiangos.update_execution=fallback")) result = Mode::Fallback;
        else if (P::equals(begin, end, "yuanxiangos.update_execution=recover")) result = Mode::Recover;
        else if (P::equals(begin, end, "yuanxiangos.update_execution=verify")) result = Mode::Verify;
        else return Mode::Invalid;
    }
    return conflict ? Mode::Invalid : result;
}

// Confirm mode consumes a fresh durable trial attempt and executes the
// candidate again. It never confirms an earlier boot by command line alone.
constexpr P::Mode storage_mode(Mode mode) {
    switch (mode) {
        case Mode::Initialize: return P::Mode::Initialize;
        case Mode::Install: return P::Mode::Install;
        case Mode::Trial:
        case Mode::Confirm: return P::Mode::Trial;
        case Mode::Fallback: return P::Mode::Rollback;
        case Mode::Recover:
        case Mode::Verify: return P::Mode::Verify;
        case Mode::Off: return P::Mode::Off;
        default: return P::Mode::Invalid;
    }
}

}
#endif
