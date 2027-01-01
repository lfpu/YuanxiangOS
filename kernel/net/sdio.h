#ifndef YUANXIANGOS_NET_SDIO_H
#define YUANXIANGOS_NET_SDIO_H
#include <stdint.h>

namespace YuanxiangOS::Net::SDIO {
constexpr uint32_t AddressLimit = 0x1ffffu;
constexpr uint8_t MaxFunction = 7;

bool cmd52_argument(bool write, uint8_t function, bool read_after_write,
                    uint32_t address, uint8_t value, uint32_t& argument);
bool cmd53_argument(bool write, uint8_t function, bool block_mode,
                    bool increment_address, uint32_t address,
                    uint16_t count, uint32_t& argument);

struct OperatingConditions {
    bool ready;
    bool memory_present;
    uint8_t functions;
    uint32_t voltage_window;
};

OperatingConditions parse_r4(uint32_t response);
bool r5_success(uint32_t response);
bool self_test();
}
#endif
