#ifndef YUANXIANGOS_SDHCI_COMMAND_H
#define YUANXIANGOS_SDHCI_COMMAND_H
#include <stdint.h>

namespace YuanxiangOS::Net::SDHCI {

// Register abstraction allows the command engine to be tested without
// touching physical storage controllers.
struct CommandIO {
    void* context;
    uint8_t (*read8)(void*, uint16_t);
    uint16_t (*read16)(void*, uint16_t);
    uint32_t (*read32)(void*, uint16_t);
    void (*write16)(void*, uint16_t, uint16_t);
    void (*write32)(void*, uint16_t, uint32_t);
    // Monotonic 10ms units, modulo 2^32. Independent of scheduler events.
    uint32_t (*ticks)(void*);
};

enum class CommandResult {
    Ok, Invalid, Busy, Timeout, ControllerError, RecoveryRequired
};

// Non-data SDIO commands only. The caller owns and has initialized the host.
// A timed-out or failed command requires explicit controller recovery.
class CommandEngine {
public:
    explicit CommandEngine(const CommandIO& io) : io_(io) {}
    CommandResult execute(uint8_t command, uint32_t argument,
                          uint32_t& response, uint32_t timeout_ticks);
    // CMD53 byte-mode PIO. The caller owns the initialized SDIO host.
    CommandResult transfer(uint32_t argument, uint8_t* buffer, uint16_t bytes, uint32_t timeout_ticks);
    bool recovery_required() const { return failed_; }
private:
    CommandIO io_;
    bool failed_ = false;
};

bool command_engine_self_test();
bool pio_self_test();
}
#endif
