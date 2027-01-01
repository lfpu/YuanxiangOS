#include "../../kernel/services/serial_management_policy.h"
#include "../../kernel/services/serial_line.h"
#include <cassert>
#include <cstdio>
#include <cstring>

namespace P = YuanxiangOS::Services::SerialPolicy;
using YuanxiangOS::Services::SerialLine;
using R = SerialLine::Result;

static void feed(SerialLine& line, const char* text) {
    while (*text) assert(line.feed(static_cast<uint8_t>(*text++)) == R::Pending);
}

int main() {
    assert(P::parse(nullptr) == P::Mode::Disabled);
    assert(P::parse("") == P::Mode::Disabled);
    assert(P::parse("yuanxiangos.mode=headless") == P::Mode::Disabled);
    assert(P::parse("yuanxiangos.serial_management=off") == P::Mode::Disabled);
    assert(P::parse("yuanxiangos.mode=headless yuanxiangos.serial_management=local") == P::Mode::Local);
    assert(P::parse("  yuanxiangos.serial_management=local\tyuanxiangos.irq=apic  ") == P::Mode::Local);
    assert(P::parse("yuanxiangos.serial_management=local yuanxiangos.serial_management=off") == P::Mode::Invalid);
    assert(P::parse("yuanxiangos.serial_management=off yuanxiangos.serial_management=local") == P::Mode::Invalid);
    assert(P::parse("yuanxiangos.serial_management=local yuanxiangos.serial_management=local") == P::Mode::Invalid);
    assert(P::parse("yuanxiangos.serial_management=invalid") == P::Mode::Invalid);
    assert(P::parse("yuanxiangos.serial_management") == P::Mode::Invalid);
    assert(P::parse("yuanxiangos.serial_management=") == P::Mode::Invalid);
    assert(P::parse("yuanxiangos.serial_management=local-extra") == P::Mode::Invalid);
    SerialLine line;
    assert(line.feed('\n') == R::Pending);
    feed(line, "service list");
    assert(line.feed('\r') == R::Ready);
    assert(std::strcmp(line.text(), "service list") == 0);
    assert(line.feed('\n') == R::Pending);
    feed(line, "service status sshx");
    assert(line.feed(8) == R::Pending);
    assert(line.feed('\n') == R::Ready);
    assert(std::strcmp(line.text(), "service status ssh") == 0);
    feed(line, "service stop ssh");
    assert(line.feed(0x1b) == R::Pending);
    assert(line.feed('\n') == R::Rejected);
    feed(line, "service start ssh");
    line.invalidate();
    assert(line.feed('\n') == R::Rejected);
    for (unsigned i = 0; i < SerialLine::Capacity; ++i)
        assert(line.feed('a') == R::Pending);
    assert(line.feed('\n') == R::Ready);
    assert(std::strlen(line.text()) == SerialLine::Capacity);
    feed(line, "service stop ssh");
    for (unsigned i = 0; i < SerialLine::Capacity; ++i)
        assert(line.feed('a') == R::Pending);
    assert(line.feed('\n') == R::Rejected);
    feed(line, "service list");
    assert(line.feed('\n') == R::Ready);
    assert(std::strcmp(line.text(), "service list") == 0);
    std::puts("PASS: serial management default-off policy, conflict rejection, bounded command input and malformed-line isolation");
    return 0;
}
