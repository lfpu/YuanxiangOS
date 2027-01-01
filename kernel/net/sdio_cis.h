#ifndef YUANXIANGOS_NET_SDIO_CIS_H
#define YUANXIANGOS_NET_SDIO_CIS_H
#include <stdint.h>

namespace YuanxiangOS::Net::SDIO {
class Bus;
struct Identity {
    uint16_t vendor;
    uint16_t device;
};
using CisRead = bool (*)(void*, uint32_t, uint8_t&);
bool parse_cis(CisRead read, void* context, uint32_t address, Identity& identity);
bool identify(Bus& bus, uint8_t function, Identity& identity);
bool cis_self_test();
}
#endif
