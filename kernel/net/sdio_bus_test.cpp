#include "sdio_bus.h"

namespace YuanxiangOS::Net::SDIO {
namespace {
struct Fixture {
    uint32_t ticks = 0;
    uint32_t argument = 0;
    uint32_t response = 0;
    uint16_t status = 0;
    uint16_t error = 0;
    unsigned commands = 0;
    unsigned negotiations = 0;
    uint32_t ocr = 0x10ff8000u;
    uint32_t rca_response = 0x12340000u;
    uint32_t select_response = 0;
    uint32_t direct_response = 0x32u;
    bool function_fixture = false;
    uint8_t enabled_functions = 0x04;
    unsigned ready_reads = 0;
    unsigned enable_writes = 0;
    bool function_never_ready = false;
    bool never_ready = false;
    bool bad_sequence = false;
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
    return offset == 0x10 ? f.response : 0;
}
void write32(void* context, uint16_t offset, uint32_t value) {
    if (offset == 0x08) static_cast<Fixture*>(context)->argument = value;
}
void write16(void* context, uint16_t offset, uint16_t value) {
    auto& f = *static_cast<Fixture*>(context);
    if (offset == 0x30) f.status &= static_cast<uint16_t>(~value);
    if (offset == 0x32) f.error &= static_cast<uint16_t>(~value);
    if (offset != 0x0e) return;
    ++f.commands;
    switch (value >> 8) {
        case 5:
            f.response = f.ocr;
            if (f.argument) {
                if (f.argument != 0x00ff8000u) f.bad_sequence = true;
                ++f.negotiations;
                if (!f.never_ready && f.negotiations >= 3) f.response |= 0x80000000u;
            }
            break;
        case 3:
            if (f.negotiations < 3 || f.argument) f.bad_sequence = true;
            f.response = f.rca_response;
            break;
        case 7:
            if (f.argument != 0x12340000u) f.bad_sequence = true;
            f.response = f.select_response;
            break;
        case 52: {
            const uint32_t address = (f.argument >> 9) & 0x1ffffu;
            const bool write = (f.argument & 0x80000000u) != 0;
            f.response = f.direct_response;
            if (f.function_fixture && address == 2) {
                if (write) {
                    f.enabled_functions = static_cast<uint8_t>(f.argument);
                    ++f.enable_writes;
                }
                f.response = f.enabled_functions;
            } else if (f.function_fixture && address == 3 && !write) {
                ++f.ready_reads;
                f.response = (!f.function_never_ready && f.ready_reads >= 3) ? f.enabled_functions : 0;
            } else if (write) {
                f.bad_sequence = true;
            }
            break;
        }
        default: f.bad_sequence = true; break;
    }
    f.status |= 1u;
}
uint32_t ticks(void* context) { return static_cast<Fixture*>(context)->ticks++; }
SDHCI::CommandIO io(Fixture& f) { return {&f, read8, read16, read32, write16, write32, ticks}; }
}

bool bus_self_test() {
    constexpr uint32_t Voltage = 0x00ff8000u;
    CardInfo card = {};
    Fixture normal;
    SDHCI::CommandEngine engine(io(normal));
    Bus bus(engine);
    uint8_t value = 0;
    if (bus.read_byte(0, 0, value)) return false;
    if (!bus.initialize(Voltage, card) || !bus.ready()) return false;
    if (card.rca != 0x1234 || card.functions != 1 || card.cccr_revision != 0x32 || card.voltage_window != Voltage) return false;
    if (normal.commands != 7 || normal.bad_sequence) return false;
    if (!bus.read_byte(1, 0x20, value) || value != 0x32 || normal.argument != 0x10004000u) return false;
    if (bus.read_byte(2, 0, value) || bus.read_byte(0, 0x20000u, value)) return false;
    normal.direct_response = 0x800u;
    if (bus.read_byte(0, 0, value) || bus.ready()) return false;

    Fixture combo;
    combo.ocr |= 1u << 27;
    SDHCI::CommandEngine combo_engine(io(combo));
    Bus combo_bus(combo_engine);
    if (combo_bus.initialize(Voltage, card) || combo.commands != 1 || combo_bus.ready()) return false;
    Fixture memory;
    memory.ocr &= ~(7u << 28);
    SDHCI::CommandEngine memory_engine(io(memory));
    Bus memory_bus(memory_engine);
    if (memory_bus.initialize(Voltage, card) || memory.commands != 1) return false;
    Fixture voltage;
    SDHCI::CommandEngine voltage_engine(io(voltage));
    Bus voltage_bus(voltage_engine);
    if (voltage_bus.initialize(1u, card) || voltage.commands != 1) return false;
    Fixture timeout;
    timeout.never_ready = true;
    SDHCI::CommandEngine timeout_engine(io(timeout));
    Bus timeout_bus(timeout_engine);
    if (timeout_bus.initialize(Voltage, card) || timeout.commands != 101 || timeout_bus.ready()) return false;
    Fixture bad_rca;
    bad_rca.rca_response = 0x12348000u;
    SDHCI::CommandEngine rca_engine(io(bad_rca));
    Bus rca_bus(rca_engine);
    if (rca_bus.initialize(Voltage, card) || bad_rca.commands != 5) return false;
    Fixture bad_select;
    bad_select.select_response = 1u << 22;
    SDHCI::CommandEngine select_engine(io(bad_select));
    Bus select_bus(select_engine);
    if (select_bus.initialize(Voltage, card) || select_bus.ready()) return false;

    Fixture activation;
    activation.function_fixture = true;
    SDHCI::CommandEngine activation_engine(io(activation));
    Bus activation_bus(activation_engine);
    if (!activation_bus.initialize(Voltage, card)) return false;
    const unsigned before = activation.commands;
    if (activation_bus.enable_function(0) || activation_bus.enable_function(2) || activation_bus.enable_function(1, 0)) return false;
    if (activation.commands != before) return false;
    if (!activation_bus.enable_function(1, 10)) return false;
    if (activation.enabled_functions != 0x06 || activation.enable_writes != 1 || activation.ready_reads != 3) return false;
    if (!activation_bus.enable_function(1, 10) || activation.enable_writes != 1) return false;

    Fixture failed_activation;
    failed_activation.function_fixture = true;
    failed_activation.function_never_ready = true;
    SDHCI::CommandEngine failed_engine(io(failed_activation));
    Bus failed_bus(failed_engine);
    if (!failed_bus.initialize(Voltage, card)) return false;
    if (failed_bus.enable_function(1, 5) || failed_bus.ready()) return false;
    if (failed_activation.enabled_functions != 0x04 || failed_activation.enable_writes != 2 || failed_activation.ready_reads != 5) return false;
    return true;
}
}
