#ifndef YUANXIANGOS_PROCESS_FILE_VIEW_PROBE_H
#define YUANXIANGOS_PROCESS_FILE_VIEW_PROBE_H

#if defined(__x86_64__) && defined(YUANXIANGOS_SERVICE_MANAGER)
#include "process.h"
#include "../port.h"
#include "../vfs/vfs.h"

namespace YuanxiangOS::Process::FileViewProbe {
namespace {

// Native AMD64 user program builder. Input paths use RIP-relative addresses
// inside the private read-only image. Output buffers use the writable user
// stack. No kernel addresses enter CPL3.
struct Program {
    static constexpr uint32_t CodeLimit = 1024;
    static constexpr uint32_t Allowed = 1024;
    static constexpr uint32_t Denied = 1152;
    static constexpr uint32_t Traversal = 1280;
    static constexpr uint32_t Root = 1408;
    static constexpr uint32_t OutputStackOffset = 512;
    static constexpr uint32_t Size = 2048;
    uint8_t image[Size]{};
    uint32_t cursor = 0;
    bool valid = true;

    void byte(uint8_t value) {
        if (cursor >= CodeLimit) { valid = false; return; }
        image[cursor++] = value;
    }
    void word(uint32_t value) {
        for (uint32_t i = 0; i < 4; ++i) byte(static_cast<uint8_t>(value >> (8 * i)));
    }
    void immediate(uint8_t reg, uint32_t value) {
        byte(static_cast<uint8_t>(0xb8 + reg)); word(value);
    }
    void address(uint8_t reg, uint32_t target) {
        byte(0x48); byte(0x8d);
        byte(static_cast<uint8_t>((reg << 3) | 5));
        word(target - (cursor + 4));
    }
    void output_address(uint8_t reg) {
        // The test image is mapped read-only. Use the private writable user
        // stack for syscall output without weakening executable protection.
        // lea reg, [rsp - 512], with a signed 32-bit displacement.
        byte(0x48); byte(0x8d);
        byte(static_cast<uint8_t>(0x84 | (reg << 3)));
        byte(0x24);
        word(0u - OutputStackOffset);
    }
    void call(uint32_t number) {
        immediate(0, number); byte(0xcd); byte(0x80);
    }
    void exit(uint32_t status) {
        immediate(3, status); call(1);
        byte(0x0f); byte(0x0b);
    }
    void expect(uint32_t value, uint32_t failure) {
        byte(0x3d); word(value); // cmp eax, immediate
        byte(0x74); byte(14);   // je over exit and UD2
        exit(failure);
    }
    void expect_positive(uint32_t failure) {
        byte(0x85); byte(0xc0); // test eax, eax
        byte(0x7f); byte(14);   // jg over exit and UD2
        exit(failure);
    }
    void path(uint32_t target, const char* name) {
        uint32_t length = 0;
        while (length < 128 && name[length]) {
            image[target + length] = static_cast<uint8_t>(name[length]);
            ++length;
        }
        if (length == 128) valid = false;
    }
    void stat(uint32_t target) {
        address(3, target); immediate(1, 128);
        output_address(2); immediate(6, 40); immediate(7, 0); call(46);
    }
    void list(uint32_t target) {
        address(3, target); immediate(1, 128); immediate(2, 0);
        output_address(6); immediate(7, 40); call(47);
    }
    void read(uint32_t target) {
        address(3, target); immediate(1, 128); immediate(2, 0);
        output_address(6); immediate(7, 8); call(48);
    }
    void open(uint32_t target) {
        address(3, target); immediate(1, 128); immediate(2, 0);
        immediate(6, 0); immediate(7, 0); call(54);
    }
    void descriptor_read() {
        byte(0x89); byte(0xc3); // mov ebx, eax (descriptor token)
        output_address(1); immediate(2, 8);
        immediate(6, 0); immediate(7, 0); call(55);
    }
    void expect_output(uint32_t value, uint32_t failure) {
        output_address(3);
        byte(0x81); byte(0x3b); word(value); // cmp dword [rbx], immediate
        byte(0x74); byte(14);
        exit(failure);
    }
};

} // namespace

inline void diagnostic_text(const char* text) {
    while (*text) {
        uint32_t spin = 0;
        while (!(inb(0x3fd) & 0x20u) && spin < 10000u) ++spin;
        if (spin == 10000u) return;
        outb(0x3f8, static_cast<uint8_t>(*text++));
    }
}

inline void diagnostic_value(uint32_t value) {
    constexpr char digits[] = "0123456789ABCDEF";
    char text[9]{};
    for (uint32_t i = 0; i < 8; ++i)
        text[i] = digits[(value >> (28 - i * 4)) & 15u];
    diagnostic_text(text);
}

inline bool run(bool restricted) {
    diagnostic_text(restricted ? "[FILE-VIEW] RESTRICTED START\r\n" :
                                 "[FILE-VIEW] DEFAULT START\r\n");
    Program program{};
    program.path(Program::Allowed, restricted ? "/LICENSE.TXT" : "/Documents/LICENSE.TXT");
    program.path(Program::Denied, "/README.TXT");
    program.path(Program::Traversal, "/../README.TXT");
    program.path(Program::Root, restricted ? "/" : "/Documents");
    constexpr uint32_t NotFound = static_cast<uint32_t>(-2);
    constexpr uint32_t LicensePrefix = 0x6563694c; // Little-endian "Lice".

    program.stat(Program::Allowed);
    program.expect(0, 10);
    program.list(Program::Root);
    program.expect(1, 11);
    program.expect_output(0x4543494c, 12); // "LICE" in directory metadata.
    program.read(Program::Allowed);
    program.expect(8, 13);
    program.expect_output(LicensePrefix, 14);
    constexpr uint32_t targets[] = {Program::Denied, Program::Traversal};
    for (uint32_t target : targets) {
        const bool denied = restricted || target == Program::Traversal;
        program.stat(target);
        program.expect(denied ? NotFound : 0, 20);
        program.read(target);
        program.expect(denied ? NotFound : 8, 21);
        program.list(target);
        program.expect(denied ? NotFound : static_cast<uint32_t>(-20), 22);
        if (denied) {
            program.open(target);
            // DescriptorOpen preserves InvalidArgument (-22) for malformed
            // paths, unlike the legacy file-query ABI which maps it to -2.
            program.expect(target == Program::Traversal ? static_cast<uint32_t>(-22) : NotFound, 23);
        }
    }
    program.open(Program::Allowed);
    program.expect_positive(30);
    program.descriptor_read();
    program.expect(8, 31);
    program.expect_output(LicensePrefix, 32);
    // Retain one descriptor across a real yield so the kernel can verify
    // that post-dispatch view changes are denied and reap closes the handle.
    program.call(0);
    program.exit(0);
    if (!program.valid) {
        diagnostic_text("[FILE-VIEW] PROGRAM CAPACITY EXCEEDED\r\n");
        return false;
    }
    diagnostic_text("[FILE-VIEW] CODE BYTES=0x");
    diagnostic_value(program.cursor);
    diagnostic_text("\r\n");

    Vfs::MountInfo before{};
    if (!Vfs::inspect_mount(1, before)) return false;
    const uint32_t pid = Manager::create_test_process(program.image, sizeof(program.image));
    if (!pid) {
        diagnostic_text("[FILE-VIEW] PROCESS CREATION FAILED\r\n");
        return false;
    }
    bool passed = !restricted || Manager::configure_file_view(pid, "/Documents");
    if (!passed) diagnostic_text("[FILE-VIEW] ROOT CONFIGURATION FAILED\r\n");
    ProcessInfo info{};
    bool yielded = false;
    if (passed) {
        for (uint32_t attempt = 0; attempt < 64; ++attempt) {
            if (!Manager::dispatch_one() || !Manager::inspect(pid, info)) break;
            if (info.state == State::Ready && info.reason == StopReason::Yield) {
                yielded = true;
                break;
            }
            if (info.state == State::Exited || info.state == State::Faulted) break;
        }
        Vfs::MountInfo pending{};
        passed = yielded && !Manager::configure_file_view(pid, "/") &&
                 Vfs::inspect_mount(before.id, pending) &&
                 pending.open_files == before.open_files + 1;
    }
    if (passed) {
        passed = false;
        for (uint32_t attempt = 0; attempt < 64; ++attempt) {
            if (!Manager::dispatch_one() || !Manager::inspect(pid, info)) break;
            if (info.state == State::Exited || info.state == State::Faulted) {
                passed = info.state == State::Exited && info.exit_code == 0;
                break;
            }
        }
    }
    diagnostic_text("[FILE-VIEW] STATE=0x");
    diagnostic_value(static_cast<uint32_t>(info.state));
    diagnostic_text(" EXIT=0x");
    diagnostic_value(info.exit_code);
    diagnostic_text(" FAULT=0x");
    diagnostic_value(info.fault_vector);
    diagnostic_text(" DISPATCHES=0x");
    diagnostic_value(info.dispatches);
    diagnostic_text(" YIELDED=0x");
    diagnostic_value(yielded ? 1u : 0u);
    diagnostic_text(" PASSED=0x");
    diagnostic_value(passed ? 1u : 0u);
    diagnostic_text("\r\n");
    const bool terminated = Manager::terminate(pid, 255);
    const bool reaped = Manager::reap(pid);
    Vfs::MountInfo after{};
    return passed && terminated && reaped && !Manager::inspect(pid, info) &&
           Vfs::inspect_mount(before.id, after) && after.open_files == before.open_files;
}

} // namespace YuanxiangOS::Process::FileViewProbe
#endif
#endif
