#include "e1000.h"
#include "../graphics/mmio_range.h"
#include "../graphics/pci.h"
#include "../memory/physical_memory.h"
#include "../port.h"

namespace GraphOS::Net::E1000 {
namespace {
using Graphics::PCI;
using Graphics::PCIDevice;
using Memory::PhysicalMemory;
using Memory::VirtualMemory;
constexpr unsigned RingSize = 16;
constexpr unsigned BufferBytes = 2048;
constexpr unsigned DataPages = (2 * RingSize * BufferBytes) / Memory::PageSize;
constexpr uint32_t Ctrl = 0x0000, Status = 0x0008, Eerd = 0x0014;
constexpr uint32_t Icr = 0x00c0, Imc = 0x00d8;
constexpr uint32_t Rctl = 0x0100, Tctl = 0x0400, Tipg = 0x0410;
constexpr uint32_t Rdbal = 0x2800, Rdbah = 0x2804, Rdlen = 0x2808;
constexpr uint32_t Rdh = 0x2810, Rdt = 0x2818;
constexpr uint32_t Tdbal = 0x3800, Tdbah = 0x3804, Tdlen = 0x3808;
constexpr uint32_t Tdh = 0x3810, Tdt = 0x3818;
constexpr uint32_t Mta = 0x5200, Ral = 0x5400, Rah = 0x5404;
constexpr uint32_t Reset = 1u << 26;
constexpr uint32_t RegisterBytes = 0x20000;

struct RxDesc {
    uint64_t address;
    uint16_t length, checksum;
    uint8_t status, errors;
    uint16_t special;
};
struct TxDesc {
    uint64_t address;
    uint16_t length;
    uint8_t cso, command, status, css;
    uint16_t special;
};
static_assert(sizeof(RxDesc) == 16 && sizeof(TxDesc) == 16);
static_assert(RingSize * sizeof(RxDesc) * 2 <= Memory::PageSize);
static_assert((DataPages * Memory::PageSize) == 2 * RingSize * BufferBytes);

uintptr_t registers = 0, buffers = 0;
volatile RxDesc* rx = nullptr;
volatile TxDesc* tx = nullptr;
unsigned next_rx = 0, next_tx = 0;
bool active = false, dropping = false;
uint8_t mac[6] = {};

uint32_t read(uint32_t offset) {
    return *reinterpret_cast<volatile uint32_t*>(registers + offset);
}
void write(uint32_t offset, uint32_t value) {
    *reinterpret_cast<volatile uint32_t*>(registers + offset) = value;
}
void barrier() { asm volatile("mfence" ::: "memory"); }

bool bar_address(const PCIDevice& dev, uintptr_t& address) {
    const uint32_t raw = PCI::read32(dev, 0x10);
    const uint32_t type = (raw >> 1) & 3u;
    if (!raw || raw == UINT32_MAX || (raw & 1u) || (type != 0 && type != 2)) return false;
    if (type == 2 && PCI::read32(dev, 0x14) != 0) return false;
    const uint64_t base = raw & 0xfffffff0u;
    if ((base & (RegisterBytes - 1)) || !Graphics::supported_mmio_range(base, RegisterBytes)) return false;
    const auto root = VirtualMemory::kernel_directory();
    if (!root) return false;
    for (uint64_t addr = base; addr < base + RegisterBytes; addr += Memory::PageSize) {
        const auto map = VirtualMemory::translate(root, static_cast<uintptr_t>(addr));
        if (!map.present || map.user || !map.writable || map.physical != addr) return false;
    }
    address = static_cast<uintptr_t>(base);
    return true;
}

void serial_char(char ch) {
    for (unsigned i = 0; i < 10000; ++i) {
        if (inb(0x3fd) & 0x20u) { outb(0x3f8, static_cast<uint8_t>(ch)); return; }
    }
}
void serial_text(const char* text) {
    while (*text) serial_char(*text++);
}
void report_ready() {
    constexpr char digits[] = "0123456789abcdef";
    serial_text("[E1000] 82540EM READY mac=");
    for (unsigned i = 0; i < 6; ++i) {
        if (i) serial_char(':');
        serial_char(digits[mac[i] >> 4]);
        serial_char(digits[mac[i] & 15]);
    }
    serial_text(link_up() ? " link=up\r\n" : " link=down\r\n");
}

bool valid_mac() {
    uint8_t present = 0;
    for (uint8_t b : mac) present |= b;
    return present && !(mac[0] & 1u);
}
bool load_mac() {
    const uint32_t low = read(Ral), high = read(Rah);
    for (unsigned i = 0; i < 4; ++i) mac[i] = static_cast<uint8_t>(low >> (8 * i));
    mac[4] = static_cast<uint8_t>(high);
    mac[5] = static_cast<uint8_t>(high >> 8);
    if (valid_mac()) return true;
    for (unsigned word = 0; word < 3; ++word) {
        write(Eerd, 1u | (word << 8));
        uint32_t value = 0;
        for (unsigned tries = 0; tries < 10000; ++tries) {
            value = read(Eerd);
            if (value & 0x10u) break;
            asm volatile("pause");
        }
        if (value == UINT32_MAX || !(value & 0x10u)) return false;
        mac[word * 2] = static_cast<uint8_t>(value >> 16);
        mac[word * 2 + 1] = static_cast<uint8_t>(value >> 24);
    }
    return valid_mac();
}
}

bool initialize() {
    if (active) return true;
    if (!PhysicalMemory::ready()) return false;
    PCIDevice devices[16];
    const unsigned count = PCI::find_class_devices(0x02, devices, 16);
    const PCIDevice* device = nullptr;
    for (unsigned i = 0; i < count; ++i) {
        const auto& candidate = devices[i];
        if (candidate.subclass == 0 && candidate.vendor == 0x8086 &&
            candidate.device == 0x100e && bar_address(candidate, registers)) {
            device = &candidate;
            break;
        }
    }
    if (!device) return false;
    const uint16_t command = PCI::read16(*device, 4);
    // Enable MMIO, keep bus mastering disabled until the rings are complete.
    PCI::write16(*device, 4, static_cast<uint16_t>((command | 2u) & ~4u));
    auto fail = [&]() {
        PCI::write16(*device, 4, static_cast<uint16_t>(command & ~4u));
        registers = 0;
        return false;
    };
    write(Imc, UINT32_MAX);
    const uint32_t control = read(Ctrl);
    if (control == UINT32_MAX) return fail();
    write(Ctrl, control | Reset);
    unsigned tries = 0;
    for (; tries < 100000 && (read(Ctrl) & Reset); ++tries) asm volatile("pause");
    if (tries == 100000) return fail();
    write(Imc, UINT32_MAX);
    (void)read(Icr);
    write(Rctl, 0);
    write(Tctl, 0);
    if (!load_mac()) return fail();

    const uintptr_t rings = PhysicalMemory::allocate();
    if (!rings) return fail();
    buffers = PhysicalMemory::allocate(DataPages);
    if (!buffers) { PhysicalMemory::release(rings); return fail(); }
    rx = reinterpret_cast<volatile RxDesc*>(rings);
    const uintptr_t tx_base = rings + RingSize * sizeof(RxDesc);
    tx = reinterpret_cast<volatile TxDesc*>(tx_base);
    for (unsigned i = 0; i < RingSize; ++i) {
        rx[i].address = buffers + i * BufferBytes;
        rx[i].length = rx[i].checksum = rx[i].special = 0;
        rx[i].status = rx[i].errors = 0;
        tx[i].address = buffers + (RingSize + i) * BufferBytes;
        tx[i].length = tx[i].special = 0;
        tx[i].cso = tx[i].command = tx[i].css = 0;
        tx[i].status = 1;
    }
    for (unsigned i = 0; i < 128; ++i) write(Mta + 4 * i, 0);
    write(Ral, uint32_t(mac[0]) | (uint32_t(mac[1]) << 8) | (uint32_t(mac[2]) << 16) | (uint32_t(mac[3]) << 24));
    write(Rah, (1u << 31) | uint32_t(mac[4]) | (uint32_t(mac[5]) << 8));
    write(Rdbal, static_cast<uint32_t>(rings)); write(Rdbah, 0);
    write(Rdlen, RingSize * sizeof(RxDesc)); write(Rdh, 0); write(Rdt, RingSize - 1);
    write(Tdbal, static_cast<uint32_t>(tx_base)); write(Tdbah, 0);
    write(Tdlen, RingSize * sizeof(TxDesc)); write(Tdh, 0); write(Tdt, 0);
    write(Tipg, 10u | (8u << 10) | (6u << 20));
    write(Ctrl, read(Ctrl) | (1u << 6)); // Set Link Up.
    barrier();
    PCI::write16(*device, 4, static_cast<uint16_t>(command | 6u));
    write(Tctl, (1u << 1) | (1u << 3) | (15u << 4) | (64u << 12));
    write(Rctl, (1u << 1) | (1u << 15) | (1u << 26)); // EN, BAM, SECRC; 2048-byte buffers.
    (void)read(Status);
    active = true;
    report_ready();
    return true;
}

bool link_up() { return active && (read(Status) & 2u); }
bool mac_address(uint8_t (&out)[6]) {
    if (!active) return false;
    for (unsigned i = 0; i < 6; ++i) out[i] = mac[i];
    return true;
}

bool transmit(const uint8_t* frame, uint16_t length) {
    if (!link_up() || !frame || length < 14 || length > MaxFrameBytes) return false;
    auto& d = tx[next_tx];
    const unsigned tail = (next_tx + 1) % RingSize;
    if (tail == read(Tdh) || !(d.status & 1u)) return false;
    auto* buffer = reinterpret_cast<uint8_t*>(buffers + (RingSize + next_tx) * BufferBytes);
    for (unsigned i = 0; i < length; ++i) buffer[i] = frame[i];
    d.length = length;
    d.command = 0x0b; // EOP | IFCS | RS.
    d.status = 0;
    barrier();
    next_tx = tail;
    write(Tdt, next_tx);
    return true;
}

void poll(Receive receive, uint32_t budget) {
    if (!active || !receive) return;
    for (uint32_t consumed = 0; consumed < budget; ++consumed) {
        auto& d = rx[next_rx];
        const uint8_t status = d.status;
        if (!(status & 1u)) break;
        barrier();
        const bool eop = (status & 2u) != 0;
        const uint16_t length = d.length;
        if (!dropping && eop && !d.errors && length >= 14 && length <= MaxFrameBytes) {
            const auto* frame = reinterpret_cast<const uint8_t*>(buffers + next_rx * BufferBytes);
            receive(frame, length);
        }
        dropping = !eop;
        d.status = 0;
        barrier();
        write(Rdt, next_rx);
        next_rx = (next_rx + 1) % RingSize;
    }
}

}
