#ifndef YUANXIANGOS_PLATFORM_AP_MULTI_LOADER_PROBE_H
#define YUANXIANGOS_PLATFORM_AP_MULTI_LOADER_PROBE_H

#if !defined(YUANXIANGOS_AP_MULTI_FIXTURE)
#error Multi-AP loader probe is acceptance-only
#endif

#include "ap_boot_fixture_page.h"
#include "ap_startup_slots.h"
#include "ap_startup_slot_payload.h"
#include "cpu_topology.h"
#include "../port.h"

namespace YuanxiangOS::Platform::ApStartup::MultiLoaderProbe {

inline void log(const char* text) {
    while (*text) {
        unsigned spin = 0;
        while (!(inb(0x3fd) & 0x20u) && spin < 10000u) ++spin;
        if (spin == 10000u) return;
        outb(0x3f8, static_cast<uint8_t>(*text++));
    }
}

inline bool requested(const char* text, bool memory_test = false, bool context_test = false, bool execute_test = false, bool timeout_test = false) {
    if (!text) return false;
    constexpr char prefix[] = "yuanxiangos.ap_startup";
    constexpr char prepare[] = "yuanxiangos.ap_startup=multi-prepare";
    constexpr char memory[] = "yuanxiangos.ap_startup=multi-memory";
    constexpr char context[] = "yuanxiangos.ap_startup=multi-context";
    constexpr char execute[] = "yuanxiangos.ap_startup=multi-execute";
    constexpr char timeout[] = "yuanxiangos.ap_startup=multi-timeout";
    if (unsigned(memory_test) + unsigned(context_test) + unsigned(execute_test) + unsigned(timeout_test) > 1) return false;
    const char* required = timeout_test ? timeout : execute_test ? execute : context_test ? context : memory_test ? memory : prepare;
    const unsigned required_length = timeout_test ? sizeof(timeout) - 1 : execute_test ? sizeof(execute) - 1 : context_test ? sizeof(context) - 1 : memory_test ? sizeof(memory) - 1 : sizeof(prepare) - 1;
    bool seen = false;
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    while (*text) {
        while (space(*text)) ++text;
        if (!*text) break;
        const char* token = text;
        unsigned length = 0;
        while (*text && !space(*text)) { ++text; ++length; }
        unsigned i = 0;
        while (i < length && prefix[i] && token[i] == prefix[i]) ++i;
        if (prefix[i]) continue;
        if (seen || length != required_length) return false;
        for (i = 0; i < length; ++i)
            if (token[i] != required[i]) return false;
        seen = true;
    }
    return seen;
}

// Read-only proof of actual loader delivery for the entire dedicated region.
// This stage does not write memory, acquire a claim or publish any context.
inline bool run(bool authorized) {
    if (!authorized || Boot::state().firmware_bits != 0 ||
        Boot::state().boot_services_active || CpuTopology::status() != CpuTopology::Status::Ready)
        return false;
    if (reinterpret_cast<uintptr_t>(__ap_boot_page_start) != SlotBase ||
        reinterpret_cast<uintptr_t>(__ap_boot_page_end) != SlotEnd) return false;
    StartupSlots slots;
    if (!slots.initialize(CpuTopology::runtime_table())) return false;
    const auto before = Memory::PhysicalMemory::stats();
    const uintptr_t root = Memory::VirtualMemory::kernel_directory();
    for (uint32_t index = 0; index < SlotCount; ++index) {
        const uint32_t address = SlotBase + index * SlotBytes;
        const auto result = BootMemoryProbe::inspect(address);
        if (result.result != BootMemoryProbe::Result::CandidateFound || result.address != address ||
            !Memory::VirtualMemory::supervisor_executable(root, address) ||
            !SlotPayload::valid_page(reinterpret_cast<const volatile uint8_t*>(uintptr_t(address)), index))
            return false;
        char message[] = "[AP-MULTI-PREPARE] SLOT=0 LOADER PAGE VERIFIED\r\n";
        message[sizeof("[AP-MULTI-PREPARE] SLOT=") - 1] = static_cast<char>('1' + index);
        log(message);
    }
    const auto after = Memory::PhysicalMemory::stats();
    return before.total_pages == after.total_pages &&
        before.free_pages == after.free_pages &&
        before.reserved_pages == after.reserved_pages &&
        before.allocated_pages == after.allocated_pages &&
        !Memory::VirtualMemory::translate(root, 0).present &&
        CpuTopology::runtime_table().online_count() == 1;
}

}
#endif
