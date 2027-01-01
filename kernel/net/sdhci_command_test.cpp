#include "sdhci_command.h"

namespace YuanxiangOS::Net::SDHCI {
namespace {
struct Fixture {
    uint32_t tick = 0;
    uint32_t argument = 0;
    uint32_t response = 0xa0ff8000u;
    uint16_t command = 0;
    uint16_t status = 0;
    uint16_t error = 0;
    uint32_t present = 0;
    unsigned issued = 0;
    bool complete = true;
    bool inject_error = false;
    bool busy_after_command = false;
};

uint8_t read8(void*, uint16_t) { return 0; }
uint16_t read16(void* context, uint16_t offset) {
    auto& f = *static_cast<Fixture*>(context);
    if (offset == 0x30) return f.status;
    if (offset == 0x32) return f.error;
    return 0;
}
uint32_t read32(void* context, uint16_t offset) {
    auto& f = *static_cast<Fixture*>(context);
    if (offset == 0x24) return f.present;
    if (offset == 0x10) return f.response;
    return 0;
}
void write16(void* context, uint16_t offset, uint16_t value) {
    auto& f = *static_cast<Fixture*>(context);
    if (offset == 0x30) f.status &= static_cast<uint16_t>(~value);
    if (offset == 0x32) f.error &= static_cast<uint16_t>(~value);
    if (offset == 0x0e) {
        f.command = value;
        ++f.issued;
        if (f.inject_error) { f.status |= 0x8000u; f.error = 1; }
        else if (f.complete) f.status |= 1u;
        if (f.busy_after_command) f.present |= 2u;
    }
}
void write32(void* context, uint16_t offset, uint32_t value) {
    if (offset == 0x08) static_cast<Fixture*>(context)->argument = value;
}
uint32_t ticks(void* context) { return static_cast<Fixture*>(context)->tick++; }
CommandIO make_io(Fixture& f) { return {&f, read8, read16, read32, write16, write32, ticks}; }
}

bool command_engine_self_test() {
    uint32_t response = 0;
    Fixture normal;
    CommandEngine engine(make_io(normal));
    if (engine.execute(5, 0x00ff8000u, response, 20) != CommandResult::Ok) return false;
    if (response != normal.response || normal.command != 0x0502u || normal.argument != 0x00ff8000u) return false;
    if (engine.execute(52, 0x982468abu, response, 20) != CommandResult::Ok) return false;
    if (normal.command != 0x341au || normal.argument != 0x982468abu) return false;
    if (engine.execute(53, 0, response, 20) != CommandResult::Invalid || normal.issued != 2) return false;
    if (engine.execute(5, 0, response, 0) != CommandResult::Invalid) return false;
    normal.present = 1;
    if (engine.execute(5, 0, response, 20) != CommandResult::Busy || normal.issued != 2) return false;
    normal.present = 0;
    if (engine.execute(3, 0, response, 20) != CommandResult::Ok || normal.command != 0x031au) return false;
    if (engine.execute(7, 0x12340000u, response, 20) != CommandResult::Ok || normal.command != 0x071bu) return false;
    Fixture timeout;
    timeout.complete = false;
    CommandEngine stalled(make_io(timeout));
    if (stalled.execute(5, 0, response, 20) != CommandResult::Timeout || response || !stalled.recovery_required()) return false;
    if (stalled.execute(52, 0, response, 20) != CommandResult::RecoveryRequired || timeout.issued != 1) return false;
    Fixture failure;
    failure.inject_error = true;
    CommandEngine broken(make_io(failure));
    if (broken.execute(52, 0, response, 20) != CommandResult::ControllerError || response || !broken.recovery_required()) return false;
    Fixture busy;
    busy.busy_after_command = true;
    CommandEngine selected(make_io(busy));
    if (selected.execute(7, 0x12340000u, response, 20) != CommandResult::Timeout || !selected.recovery_required()) return false;
    Fixture wrap;
    wrap.tick = UINT32_MAX - 4u;
    wrap.complete = false;
    CommandEngine wrapping(make_io(wrap));
    if (wrapping.execute(5, 0, response, 20) != CommandResult::Timeout) return false;
    return true;
}
}
