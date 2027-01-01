#include "sdhci_command.h"
#include "sdio.h"

namespace YuanxiangOS::Net::SDHCI {
namespace {
struct Fixture {
    uint32_t tick = 0;
    uint32_t argument = 0;
    uint32_t response = 0;
    uint16_t command = 0;
    uint16_t block_size = 0;
    uint16_t block_count = 0;
    uint16_t mode = 0;
    uint16_t status = 0;
    uint32_t words[128] = {};
    unsigned position = 0;
    unsigned issued = 0;
    bool suppress_ready = false;
    bool suppress_complete = false;
};
uint8_t read8(void*, uint16_t) { return 0; }
uint16_t read16(void* context, uint16_t offset) {
    auto& f = *static_cast<Fixture*>(context);
    return offset == 0x30 ? f.status : 0;
}
void advance(Fixture& f) {
    ++f.position;
    if (f.position == (uint32_t(f.block_size) + 3u) / 4u && !f.suppress_complete) f.status |= 2u;
}
uint32_t read32(void* context, uint16_t offset) {
    auto& f = *static_cast<Fixture*>(context);
    if (offset == 0x10) return f.response;
    if (offset == 0x20 && f.position < 128) {
        const uint32_t word = f.words[f.position];
        advance(f);
        return word;
    }
    return 0;
}
void write16(void* context, uint16_t offset, uint16_t value) {
    auto& f = *static_cast<Fixture*>(context);
    switch (offset) {
        case 0x04: f.block_size = value; break;
        case 0x06: f.block_count = value; break;
        case 0x0c: f.mode = value; break;
        case 0x30: f.status &= static_cast<uint16_t>(~value); break;
        case 0x0e:
            f.command = value;
            ++f.issued;
            f.position = 0;
            f.status |= 1u;
            if (!f.suppress_ready) f.status |= (f.mode & 0x10u) ? 0x20u : 0x10u;
            break;
        default: break;
    }
}
void write32(void* context, uint16_t offset, uint32_t value) {
    auto& f = *static_cast<Fixture*>(context);
    if (offset == 0x08) f.argument = value;
    if (offset == 0x20 && f.position < 128) {
        f.words[f.position] = value;
        advance(f);
    }
}
uint32_t ticks(void* context) { return static_cast<Fixture*>(context)->tick++; }
CommandIO make_io(Fixture& f) { return {&f, read8, read16, read32, write16, write32, ticks}; }
}

bool pio_self_test() {
    uint32_t argument = 0;
    if (!SDIO::cmd53_argument(false, 1, false, true, 0x100, 5, argument)) return false;
    Fixture input;
    input.words[0] = 0x04030201u;
    input.words[1] = 0x08070605u;
    CommandEngine reader(make_io(input));
    uint8_t buffer[7] = {0xaa, 0, 0, 0, 0, 0, 0xbb};
    if (reader.transfer(argument, buffer + 1, 5, 20) != CommandResult::Ok) return false;
    if (input.command != 0x353au || input.block_size != 5 || input.block_count != 1 || input.mode != 0x10u || input.position != 2) return false;
    if (buffer[0] != 0xaa || buffer[6] != 0xbb) return false;
    for (unsigned i = 0; i != 5; ++i) if (buffer[i + 1] != i + 1) return false;
    if (reader.transfer(argument, buffer + 1, 4, 20) != CommandResult::Invalid || input.issued != 1) return false;
    Fixture output;
    CommandEngine writer(make_io(output));
    if (!SDIO::cmd53_argument(true, 1, false, false, 0x100, 5, argument)) return false;
    if (writer.transfer(argument, buffer + 1, 5, 20) != CommandResult::Ok) return false;
    if (output.mode != 0 || output.words[0] != 0x04030201u || output.words[1] != 5u) return false;
    Fixture full;
    CommandEngine full_reader(make_io(full));
    uint8_t block[512];
    for (unsigned i = 0; i != 128; ++i) full.words[i] = 0xa5a5a5a5u;
    if (!SDIO::cmd53_argument(false, 1, false, false, 0x100, 512, argument)) return false;
    if (full_reader.transfer(argument, block, 512, 20) != CommandResult::Ok || full.position != 128) return false;
    for (uint8_t value : block) if (value != 0xa5u) return false;
    if (!SDIO::cmd53_argument(false, 1, false, true, 0x100, 5, argument)) return false;
    for (unsigned scenario = 0; scenario != 3; ++scenario) {
        Fixture fault;
        fault.suppress_ready = scenario == 0;
        fault.suppress_complete = scenario == 1;
        fault.response = scenario == 2 ? 0x800u : 0u;
        CommandEngine engine(make_io(fault));
        for (unsigned i = 1; i != 6; ++i) buffer[i] = 0xff;
        const auto result = engine.transfer(argument, buffer + 1, 5, 20);
        if (result != (scenario < 2 ? CommandResult::Timeout : CommandResult::ControllerError)) return false;
        if (!engine.recovery_required()) return false;
        for (unsigned i = 1; i != 6; ++i) if (buffer[i]) return false;
        if (buffer[0] != 0xaa || buffer[6] != 0xbb) return false;
        if (engine.transfer(argument, buffer + 1, 5, 20) != CommandResult::RecoveryRequired || fault.issued != 1) return false;
    }
    return true;
}
}
