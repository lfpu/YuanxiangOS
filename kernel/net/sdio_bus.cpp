#include "sdio_bus.h"

namespace YuanxiangOS::Net::SDIO {
namespace {
constexpr uint32_t CommandTimeout = 20;
constexpr unsigned MaxOperatingConditionAttempts = 100;
constexpr uint32_t R6ErrorMask = 0xe000u;
constexpr uint32_t R1ErrorMask = 0xfdffe008u;
}

bool Bus::initialize(uint32_t supported_voltage, CardInfo& card) {
    card = {};
    if (ready_ || engine_.recovery_required()) return false;
    functions_ = 0;
    supported_voltage &= 0x00ffffffu;
    if (!supported_voltage) return false;
    uint32_t response = 0;
    // CMD5 with zero argument queries SDIO capabilities without selecting
    // a voltage or issuing any memory-card read/write commands.
    if (engine_.execute(5, 0, response, CommandTimeout) != SDHCI::CommandResult::Ok) return false;
    auto conditions = parse_r4(response);
    if (!conditions.functions || conditions.memory_present) return false;
    const uint32_t voltage = conditions.voltage_window & supported_voltage;
    if (!voltage) return false;
    const uint8_t functions = conditions.functions;
    bool operational = false;
    for (unsigned attempt = 0; attempt != MaxOperatingConditionAttempts; ++attempt) {
        if (engine_.execute(5, voltage, response, CommandTimeout) != SDHCI::CommandResult::Ok) return false;
        conditions = parse_r4(response);
        if (conditions.memory_present || conditions.functions != functions || !(conditions.voltage_window & voltage)) return false;
        if (conditions.ready) { operational = true; break; }
    }
    if (!operational) return false;
    if (engine_.execute(3, 0, response, CommandTimeout) != SDHCI::CommandResult::Ok) return false;
    if (response & R6ErrorMask) return false;
    const uint16_t rca = static_cast<uint16_t>(response >> 16);
    if (!rca) return false;
    if (engine_.execute(7, uint32_t(rca) << 16, response, CommandTimeout) != SDHCI::CommandResult::Ok) return false;
    if (response & R1ErrorMask) return false;
    functions_ = functions;
    ready_ = true;
    uint8_t revision = 0;
    if (!read_byte(0, 0, revision)) {
        ready_ = false;
        functions_ = 0;
        return false;
    }
    card = {rca, functions, revision, voltage};
    return true;
}

bool Bus::read_byte(uint8_t function, uint32_t address, uint8_t& value) {
    value = 0;
    if (!ready_ || function > functions_ || engine_.recovery_required()) return false;
    uint32_t argument = 0, response = 0;
    if (!cmd52_argument(false, function, false, address, 0, argument)) return false;
    if (engine_.execute(52, argument, response, CommandTimeout) != SDHCI::CommandResult::Ok || !r5_success(response)) {
        ready_ = false;
        return false;
    }
    value = static_cast<uint8_t>(response);
    return true;
}

}

namespace YuanxiangOS::Net::SDIO {
bool Bus::read_bytes(uint8_t function, uint32_t address, bool increment, uint8_t* buffer, uint16_t bytes) {
    if (!ready_ || function > functions_ || !buffer || engine_.recovery_required()) return false;
    uint32_t argument = 0;
    if (!cmd53_argument(false, function, false, increment, address, bytes, argument)) return false;
    if (engine_.transfer(argument, buffer, bytes, 100) != SDHCI::CommandResult::Ok) {
        ready_ = false;
        return false;
    }
    return true;
}
}

namespace YuanxiangOS::Net::SDIO {

bool Bus::write_byte(uint8_t function, uint32_t address, uint8_t value) {
    if (!ready_ || function > functions_ || engine_.recovery_required()) return false;
    uint32_t argument = 0, response = 0;
    if (!cmd52_argument(true, function, false, address, value, argument)) return false;
    if (engine_.execute(52, argument, response, CommandTimeout) != SDHCI::CommandResult::Ok || !r5_success(response)) {
        ready_ = false;
        return false;
    }
    return true;
}

bool Bus::enable_function(uint8_t function, uint32_t attempts) {
    if (!ready_ || function == 0 || function > functions_ || !attempts || attempts > 1000) return false;
    constexpr uint32_t IoEnable = 0x02;
    constexpr uint32_t IoReady = 0x03;
    const uint8_t mask = static_cast<uint8_t>(1u << function);
    uint8_t enabled = 0;
    if (!read_byte(0, IoEnable, enabled)) return false;
    if (!(enabled & mask) && !write_byte(0, IoEnable, static_cast<uint8_t>(enabled | mask))) return false;
    for (uint32_t attempt = 0; attempt < attempts; ++attempt) {
        uint8_t actual = 0;
        if (!read_byte(0, IoReady, actual)) return false;
        if (actual & mask) return true;
    }
    // Undo only the function enable bit introduced by this operation.
    if (!(enabled & mask)) {
        uint8_t current = 0;
        if (read_byte(0, IoEnable, current)) write_byte(0, IoEnable, static_cast<uint8_t>(current & ~mask));
    }
    ready_ = false;
    return false;
}

}
