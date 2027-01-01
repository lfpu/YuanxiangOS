#include "../../kernel/boot/acpi_madt.h"
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <vector>

using namespace YuanxiangOS::Boot::ACPI;
namespace {
constexpr uint64_t Base = 0x100000;
using Bytes = std::vector<uint8_t>;

void put32(Bytes& data, unsigned offset, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) data[offset + i] = uint8_t(value >> (i * 8));
}
void append(Bytes& data, std::initializer_list<uint8_t> entry) {
    data.insert(data.end(), entry.begin(), entry.end());
}
void finish(Bytes& data) {
    put32(data, 4, static_cast<uint32_t>(data.size()));
    data[9] = 0;
    uint8_t sum = 0;
    for (auto byte : data) sum = uint8_t(sum + byte);
    data[9] = uint8_t(0u - sum);
}
Bytes fixture() {
    Bytes data(44, 0);
    data[0] = 'A'; data[1] = 'P'; data[2] = 'I'; data[3] = 'C';
    data[8] = 5;
    put32(data, 36, 0xfee00000);
    put32(data, 40, 1);
    append(data, {0, 8, 0, 0, 1, 0, 0, 0});
    append(data, {0, 8, 1, 1, 1, 0, 0, 0});
    append(data, {1, 12, 2, 0, 0, 0, 0xc0, 0xfe, 0, 0, 0, 0});
    append(data, {2, 10, 0, 0, 2, 0, 0, 0, 0, 0});
    append(data, {2, 10, 0, 9, 9, 0, 0, 0, 15, 0});
    finish(data);
    return data;
}
bool read(void* context, uint64_t address, void* destination, uint32_t bytes) {
    const auto& data = *static_cast<const Bytes*>(context);
    if (address < Base || address - Base > data.size() || bytes > data.size() - (address - Base)) return false;
    auto* output = static_cast<uint8_t*>(destination);
    for (uint32_t i = 0; i < bytes; ++i) output[i] = data[address - Base + i];
    return true;
}
bool parse(Bytes& data, InterruptTopology& output) {
    const Table table{Base, static_cast<uint32_t>(data.size()), {'A','P','I','C',0}};
    return parse_madt(table, read, &data, output);
}
void reject(Bytes data) {
    static unsigned case_number = 0;
    fprintf(stderr, "[MADT TEST] Reject case %u\n", ++case_number);
    finish(data);
    InterruptTopology topology{};
    topology.cpu_count = 99;
    assert(!parse(data, topology));
    assert(topology.cpu_count == 0 && topology.local_apic_address == 0 && topology.io_controller_count == 0);
}
}

int main() {
    auto data = fixture();
    InterruptTopology topology{};
    assert(parse(data, topology));
    assert(topology.cpu_count == 2 && topology.enabled_cpu_count == 2);
    assert(topology.legacy_pic_present && topology.local_apic_address == 0xfee00000);
    assert(topology.io_controller_count == 1 && topology.io_controllers[0].address == 0xfec00000);
    assert(topology.override_count == 2);
    uint32_t gsi = 0;
    bool low = false, level = false;
    assert(resolve_isa_irq(topology, 0, gsi, low, level) && gsi == 2 && !low && !level);
    assert(resolve_isa_irq(topology, 1, gsi, low, level) && gsi == 1 && !low && !level);
    assert(resolve_isa_irq(topology, 9, gsi, low, level) && gsi == 9 && low && level);
    assert(!resolve_isa_irq(topology, 16, gsi, low, level));
    data = fixture(); data[9] ^= 1; assert(!parse(data, topology));
    data = fixture(); data[0] = 'X'; reject(data);
    data = fixture(); data[45] = 0; reject(data);
    data = fixture(); data[45] = 255; reject(data);
    data = fixture(); data.pop_back(); reject(data);
    data = fixture(); data[55] = 0; reject(data); // duplicate APIC ID
    data = fixture(); data[54] = 0; reject(data); // duplicate processor UID
    data = fixture(); data[48] = 4; reject(data); // reserved CPU flags
    data = fixture(); data[48] = 0; data[56] = 0; reject(data); // no enabled CPU
    data = fixture(); data[64] = 1; reject(data); // unaligned IOAPIC MMIO
    data = fixture(); data[74] = 1; reject(data); // unsupported override bus
    data = fixture(); data[80] = 2; reject(data); // reserved polarity
    data = fixture(); append(data, {2,10,0,0,3,0,0,0,0,0}); reject(data);
    data = fixture(); append(data, {1,12,2,0,0,0,0xd0,0xfe,24,0,0,0}); reject(data);
    data = fixture(); append(data, {5,12,0,0,0,0,0xe0,0xfe,1,0,0,0}); finish(data);
    assert(parse(data, topology) && topology.local_apic_address == 0x1fee00000ULL);
    append(data, {5,12,0,0,0,0,0xe0,0xfe,2,0,0,0}); reject(data);
    data = fixture(); append(data, {9,16,0,0,0,1,0,0,1,0,0,0,2,0,0,0}); finish(data);
    assert(parse(data, topology) && topology.cpu_count == 3 && topology.enabled_cpu_count == 3);
    assert(topology.cpus[2].x2apic && topology.cpus[2].apic_id == 256);
    data = fixture(); append(data, {9,16,0,0,0,0,0,0,1,0,0,0,2,0,0,0}); reject(data);
    data = fixture(); append(data, {0,8,3,3,2,0,0,0}); append(data, {127,3,0}); finish(data);
    assert(parse(data, topology) && topology.cpu_count == 3 && topology.enabled_cpu_count == 2);
    assert(topology.cpus[2].online_capable && !topology.cpus[2].enabled && topology.unknown_entry_count == 1);
    return 0;
}
