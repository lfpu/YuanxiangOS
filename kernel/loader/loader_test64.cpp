#include "loader_test.h"
#include "elf_loader.h"
#include "elf64.h"
#include "../memory/physical_memory.h"

namespace YuanxiangOS {
namespace Loader {
namespace {

using namespace ELF64;
using Memory::PhysicalMemory;

// Synthetic ELF fixture for deterministic loader tests. Never executed.
// RX segment at 0x1000; RW segment at 0x2000 with zero-filled tail.
alignas(16) uint8_t fixture[0x2100];
constexpr uint32_t TextAddress = 0x1000;
constexpr uint32_t DataAddress = 0x2000;
constexpr uint32_t DynamicAddress = 0x2020;
constexpr uint32_t RelocationAddress = 0x2080;

Header& header() {
    return *reinterpret_cast<Header*>(fixture);
}

ProgramHeader* programs() {
    return reinterpret_cast<ProgramHeader*>(fixture + sizeof(Header));
}

DynamicEntry* dynamic_entries() {
    return reinterpret_cast<DynamicEntry*>(fixture + DynamicAddress);
}

Relocation& relocation() {
    return *reinterpret_cast<Relocation*>(fixture + RelocationAddress);
}

uint64_t& relocation_target() {
    return *reinterpret_cast<uint64_t*>(fixture + DataAddress);
}

void make_fixture() {
    volatile uint8_t* clear = fixture;
    for (uint32_t i = 0; i < sizeof(fixture); ++i) clear[i] = 0;
    auto& h = header();
    h.ident[0] = 0x7F;
    h.ident[1] = 'E';
    h.ident[2] = 'L';
    h.ident[3] = 'F';
    h.ident[4] = Class64;
    h.ident[5] = LittleEndian;
    h.ident[6] = CurrentVersion;
    h.type = DynamicObject;
    h.machine = MachineX86_64;
    h.version = CurrentVersion;
    h.entry = TextAddress;
    h.phoff = sizeof(Header);
    h.ehsize = sizeof(Header);
    h.phentsize = sizeof(ProgramHeader);
    h.phnum = 3;

    auto* p = programs();
    p[0] = {ProgramLoad, FlagRead | FlagExecute, TextAddress, TextAddress, 0, 16, 16, 4096};
    p[1] = {ProgramLoad, FlagRead | FlagWrite, DataAddress, DataAddress, 0, 0x100, 0x200, 4096};
    p[2] = {ProgramDynamic, FlagRead | FlagWrite, DynamicAddress, DynamicAddress, 0, 64, 64, 8};

    fixture[TextAddress] = 0xC3;
    fixture[TextAddress + 1] = 0xA5;
    // RELA must use the explicit addend rather than the target's old contents.
    relocation_target() = 0xABCDEF0123456789ULL;
    auto* d = dynamic_entries();
    d[0] = {DT_Rela, RelocationAddress};
    d[1] = {DT_RelaSize, sizeof(Relocation)};
    d[2] = {DT_RelaEntry, sizeof(Relocation)};
    d[3] = {DT_Null, 0};
    relocation() = {DataAddress, RelocationRelative, TextAddress};
}

bool rejected_without_leak(uint32_t bytes = sizeof(fixture)) {
    const auto before = PhysicalMemory::stats();
    LoadedImage image = {};
    const Result result = ElfLoader::load(fixture, bytes, &image);
    const bool rejected = result != Result::Ok && image.allocation == 0;
    if (image.allocation) ElfLoader::unload(&image);
    const auto after = PhysicalMemory::stats();
    return rejected && before.free_pages == after.free_pages &&
           before.allocated_pages == after.allocated_pages;
}

} // namespace

bool self_test() {
    if (!PhysicalMemory::ready()) return false;
    bool ok = true;
    const auto baseline = PhysicalMemory::stats();
    make_fixture();
    if (ElfLoader::validate(fixture, sizeof(fixture)) != Result::Ok) return false;

    LoadedImage image = {};
    if (ElfLoader::load(fixture, sizeof(fixture), &image) != Result::Ok) return false;
    const uintptr_t text = image.allocation;
    const uintptr_t data = image.allocation + 0x1000u;
    if (image.virtual_base != TextAddress || image.page_count != 2 ||
        image.image_size != 8192u || image.entry != text || image.segment_count != 2) ok = false;
    if (!ElfLoader::contains(image, text, 16, FlagExecute)) ok = false;
    if (ElfLoader::contains(image, text, 1, FlagWrite)) ok = false;
    if (ElfLoader::contains(image, data, 1, FlagExecute)) ok = false;
    if (!ElfLoader::contains(image, data, 0x200, FlagWrite)) ok = false;
    if (ElfLoader::contains(image, text + 16, 1, FlagRead)) ok = false;
    if (ElfLoader::contains(image, image.allocation + image.image_size, 1, 0)) ok = false;
    if (ElfLoader::contains(image, text, 0, FlagRead)) ok = false;
    const auto* text_bytes = reinterpret_cast<const volatile uint8_t*>(text);
    const auto* data_bytes = reinterpret_cast<const volatile uint8_t*>(data);
    if (text_bytes[0] != 0xC3 || text_bytes[1] != 0xA5) ok = false;
    if (*reinterpret_cast<const volatile uint64_t*>(data) != text) ok = false;
    for (uint32_t i = 0x100; i < 0x200; ++i) {
        if (data_bytes[i] != 0) ok = false;
    }
    if (PhysicalMemory::stats().allocated_pages != baseline.allocated_pages + 2) ok = false;
    // Loading into an already-owned output must not replace or leak it.
    if (ElfLoader::load(fixture, sizeof(fixture), &image) == Result::Ok) ok = false;
    if (!ElfLoader::unload(&image) || image.allocation || image.entry || image.page_count) ok = false;
    if (ElfLoader::unload(&image)) ok = false;

    // Reject malformed or unsupported images without retaining pages.
    make_fixture();
    if (!rejected_without_leak(10)) ok = false;
    make_fixture();
    header().ident[0] = 0;
    if (!rejected_without_leak()) ok = false;
    make_fixture();
    header().ident[4] = 1;
    if (!rejected_without_leak()) ok = false;
    make_fixture();
    header().machine = 3;
    if (!rejected_without_leak()) ok = false;
    make_fixture();
    header().phoff = 0x100000040ULL;
    if (!rejected_without_leak()) ok = false;
    make_fixture();
    header().phnum = 33;
    if (!rejected_without_leak()) ok = false;
    make_fixture();
    header().entry = DataAddress;
    if (!rejected_without_leak()) ok = false;
    make_fixture();
    programs()[0].flags |= FlagWrite;
    if (!rejected_without_leak()) ok = false;
    make_fixture();
    programs()[0].filesz = 17;
    if (!rejected_without_leak()) ok = false;
    make_fixture();
    programs()[0].offset = sizeof(fixture);
    if (!rejected_without_leak()) ok = false;
    make_fixture();
    programs()[0].align = 3;
    if (!rejected_without_leak()) ok = false;
    make_fixture();
    programs()[0].memsz = 0x1100;
    if (!rejected_without_leak()) ok = false;
    make_fixture();
    programs()[1].memsz = MaxImageBytes;
    if (!rejected_without_leak()) ok = false;
    make_fixture();
    programs()[2].type = ProgramInterpreter;
    if (!rejected_without_leak()) ok = false;
    make_fixture();
    dynamic_entries()[3] = {DT_Needed, 1};
    if (!rejected_without_leak()) ok = false;
    make_fixture();
    dynamic_entries()[2].value = 4;
    if (!rejected_without_leak()) ok = false;
    make_fixture();
    relocation().info = 1;
    if (!rejected_without_leak()) ok = false;
    make_fixture();
    relocation().info = (1ULL << 32) | RelocationRelative;
    if (!rejected_without_leak()) ok = false;
    make_fixture();
    relocation().offset = TextAddress;
    if (!rejected_without_leak()) ok = false;
    make_fixture();
    relocation().offset = DataAddress + 1;
    if (!rejected_without_leak()) ok = false;
    make_fixture();
    relocation().offset = DynamicAddress;
    if (!rejected_without_leak()) ok = false;
    make_fixture();
    relocation().offset = RelocationAddress;
    if (!rejected_without_leak()) ok = false;

    // Reject invalid explicit RELA addends without retaining physical pages.
    make_fixture();
    relocation().addend = -1;
    if (!rejected_without_leak()) ok = false;
    make_fixture();
    relocation().addend = 0x100001000LL;
    if (!rejected_without_leak()) ok = false;
    make_fixture();
    relocation().offset = 0x100002000ULL;
    if (!rejected_without_leak()) ok = false;
    make_fixture();
    programs()[1].memsz = UINT64_MAX;
    if (!rejected_without_leak()) ok = false;

    // Repeated load/unload must leave all physical page counts unchanged.
    make_fixture();
    for (uint32_t i = 0; i < 32; ++i) {
        LoadedImage temporary = {};
        if (ElfLoader::load(fixture, sizeof(fixture), &temporary) != Result::Ok) {
            ok = false;
            break;
        }
        if (!ElfLoader::unload(&temporary)) {
            ok = false;
            break;
        }
    }
    const auto final = PhysicalMemory::stats();
    return ok && final.free_pages == baseline.free_pages &&
           final.allocated_pages == baseline.allocated_pages &&
           final.reserved_pages == baseline.reserved_pages;
}

} // namespace Loader
} // namespace YuanxiangOS
