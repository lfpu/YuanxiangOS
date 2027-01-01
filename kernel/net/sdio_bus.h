#ifndef YUANXIANGOS_NET_SDIO_BUS_H
#define YUANXIANGOS_NET_SDIO_BUS_H
#include "sdio.h"
#include "sdhci_command.h"

namespace YuanxiangOS::Net::SDIO {

struct CardInfo {
    uint16_t rca;
    uint8_t functions;
    uint8_t cccr_revision;
    uint32_t voltage_window;
};

// Requires an exclusively owned, powered and clocked SDIO host.
// Discovery deliberately rejects memory and combo cards.
class Bus {
public:
    explicit Bus(SDHCI::CommandEngine& engine) : engine_(engine) {}
    bool initialize(uint32_t supported_voltage, CardInfo& card);
    bool read_byte(uint8_t function, uint32_t address, uint8_t& value);
    bool read_bytes(uint8_t function, uint32_t address, bool increment, uint8_t* buffer, uint16_t bytes);
    bool write_byte(uint8_t function, uint32_t address, uint8_t value);
    bool enable_function(uint8_t function, uint32_t attempts = 100);
    bool ready() const { return ready_; }
private:
    SDHCI::CommandEngine& engine_;
    bool ready_ = false;
    uint8_t functions_ = 0;
};

bool bus_self_test();
}
#endif
