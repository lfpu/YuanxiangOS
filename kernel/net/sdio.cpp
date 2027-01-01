#include "sdio.h"

namespace YuanxiangOS::Net::SDIO {

bool cmd52_argument(bool write, uint8_t function, bool read_after_write,
                    uint32_t address, uint8_t value, uint32_t& argument) {
    argument = 0;
    if (function > MaxFunction || address > AddressLimit || (!write && read_after_write)) return false;
    argument = (write ? (1u << 31) : 0u) |
               (uint32_t(function) << 28) |
               (read_after_write ? (1u << 27) : 0u) |
               (address << 9) | uint32_t(value);
    return true;
}

bool cmd53_argument(bool write, uint8_t function, bool block_mode,
                    bool increment_address, uint32_t address,
                    uint16_t count, uint32_t& argument) {
    argument = 0;
    if (function > MaxFunction || address > AddressLimit || !count ||
        count > (block_mode ? 511u : 512u)) return false;
    if (!block_mode && increment_address && uint32_t(count - 1u) > AddressLimit - address) return false;
    argument = (write ? (1u << 31) : 0u) |
               (uint32_t(function) << 28) |
               (block_mode ? (1u << 27) : 0u) |
               (increment_address ? (1u << 26) : 0u) |
               (address << 9) | (uint32_t(count) & 0x1ffu);
    return true;
}

OperatingConditions parse_r4(uint32_t response) {
    return {(response & (1u << 31)) != 0,
            (response & (1u << 27)) != 0,
            static_cast<uint8_t>((response >> 28) & 7u),
            response & 0x00ffffffu};
}

bool r5_success(uint32_t response) {
    constexpr uint32_t ErrorMask = (1u << 15) | (1u << 14) |
                                   (1u << 11) | (1u << 9) | (1u << 8);
    return !(response & ErrorMask);
}

bool self_test() {
    uint32_t argument = 0;
    if (!cmd52_argument(false, 0, false, 0, 0, argument) || argument != 0) return false;
    if (!cmd52_argument(true, 1, true, 0x1234u, 0xabu, argument) || argument != 0x982468abu) return false;
    if (cmd52_argument(false, 8, false, 0, 0, argument) || argument) return false;
    if (cmd52_argument(false, 0, true, 0, 0, argument)) return false;
    if (cmd52_argument(true, 1, false, 0x20000u, 0, argument)) return false;
    if (!cmd53_argument(false, 1, false, true, 0x100u, 512, argument) || argument != 0x14020000u) return false;
    if (!cmd53_argument(true, 2, true, false, 0x20u, 4, argument) || argument != 0xa8004004u) return false;
    if (cmd53_argument(false, 1, true, false, 0, 512, argument)) return false;
    if (cmd53_argument(false, 1, false, true, AddressLimit, 2, argument)) return false;
    if (cmd53_argument(false, 1, false, false, 0, 0, argument)) return false;
    const auto conditions = parse_r4(0xa8ff8000u);
    if (!conditions.ready || !conditions.memory_present || conditions.functions != 2 || conditions.voltage_window != 0xff8000u) return false;
    if (!r5_success(0) || !r5_success(0xab)) return false;
    const unsigned errors[] = {15, 14, 11, 9, 8};
    for (unsigned bit : errors) if (r5_success(1u << bit)) return false;
    return true;
}

}
