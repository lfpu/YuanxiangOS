#if defined(__x86_64__)
#include "../loader/elf64.h"
#endif
#include "user_probe_test.h"
#include "process.h"
#include "../fs.h"
#include "../loader/user_elf_loader.h"
#include "../memory/physical_memory.h"
#include "../port.h"

namespace GraphOS {
namespace Process {
namespace {

void serial_char(char ch) {
    for (uint32_t i = 0; i < 100000u; ++i) {
        if (inb(0x3FD) & 0x20u) {
            outb(0x3F8, static_cast<uint8_t>(ch));
            return;
        }
    }
}

void serial_text(const char* text) {
    while (*text) serial_char(*text++);
}

void serial_hex(uintptr_t value) {
    const char* digits = "0123456789ABCDEF";
    for (int shift = sizeof(uintptr_t) * 8 - 4; shift >= 0; shift -= 4)
        serial_char(digits[(value >> shift) & 15u]);
}

bool equal_pages(const Memory::PhysicalMemoryStats& a,
                 const Memory::PhysicalMemoryStats& b) {
    return a.total_pages == b.total_pages &&
           a.free_pages == b.free_pages &&
           a.reserved_pages == b.reserved_pages &&
           a.allocated_pages == b.allocated_pages;
}

bool finished(const ProcessInfo& info) {
    return info.state == State::Exited || info.state == State::Faulted;
}

void report(const ProcessInfo& info) {
    serial_text("\r\n[USERELF] pid=0x"); serial_hex(info.pid);
    serial_text(" state=0x"); serial_hex(static_cast<uint32_t>(info.state));
    serial_text(" exit=0x"); serial_hex(info.exit_code);
    serial_text(" fault=0x"); serial_hex(info.fault_vector);
    serial_text(" address=0x"); serial_hex(info.fault_address);
    serial_text(" dispatches=0x"); serial_hex(info.dispatches);
    serial_text("\r\n");
}

}

bool run_user_probe_test() {
    if (!Manager::ready()) return false;
    FS::Handle file = {};
    if (!FS::open("/Applications/UserProbe.gapp", &file)) {
        serial_text("[USERELF] FILE TEST SKIPPED: UserProbe absent\r\n");
        return true;
    }
    if (!file.entry || !file.entry->data) return false;
    #if defined(__x86_64__)
    ELF64::Header header = {};
#else
    ELF32::Header header = {};
#endif
    if (FS::read(&file, &header, sizeof(header)) != sizeof(header)) return false;
    if (header.type != 2u || header.entry != UserImageBase) return false;
    Loader::UserLoadPlan plan = {};
    if (!Loader::UserElfLoader::validate(file.entry->data, file.entry->size, plan)) return false;
    serial_text("[USERELF] FILE OPEN /Applications/UserProbe.gapp\r\n");

    const auto baseline = Memory::PhysicalMemory::stats();
    // Invalid executable input must not allocate process resources.
    if (Manager::create_elf_process(file.entry->data, 51u)) return false;
    if (!equal_pages(baseline, Memory::PhysicalMemory::stats())) return false;

    const uint32_t a = Manager::create_elf_process(file.entry->data, file.entry->size);
    const uint32_t b = Manager::create_elf_process(file.entry->data, file.entry->size);
    bool ok = a && b && a != b;
    ProcessInfo ai = {}, bi = {};
    if (ok) {
        for (uint32_t i = 0; i < 256u; ++i) {
            if (!Manager::inspect(a, ai) || !Manager::inspect(b, bi)) {
                ok = false;
                break;
            }
            if (finished(ai) && finished(bi)) break;
            if (!Manager::dispatch_one()) {
                ok = false;
                break;
            }
        }
        if (!Manager::inspect(a, ai) || !Manager::inspect(b, bi)) ok = false;
        report(ai);
        report(bi);
        if (ai.state != State::Exited || bi.state != State::Exited ||
            ai.exit_code != 0 || bi.exit_code != 0 ||
            ai.dispatches < 2 || bi.dispatches < 2) ok = false;
    }
    if (a) {
        if (!Manager::terminate(a, 0xFFFFFFFFu) || !Manager::reap(a)) ok = false;
    }
    if (b) {
        if (!Manager::terminate(b, 0xFFFFFFFFu) || !Manager::reap(b)) ok = false;
    }
    if (!equal_pages(baseline, Memory::PhysicalMemory::stats())) ok = false;
    if (Memory::VirtualMemory::active_directory() != Memory::VirtualMemory::kernel_directory()) ok = false;
    if (Manager::current_pid()) ok = false;
    serial_text(ok ? "[USERELF] FILE EXECUTION PASS\r\n" : "[USERELF] FILE EXECUTION FAILED\r\n");
    return ok;
}

}
}
