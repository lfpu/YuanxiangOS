#include "../../kernel/boot/boot_mode.h"
#include <cassert>
#include <cstdio>

using GraphOS::Boot::Mode;
using GraphOS::Boot::parse_mode;

int main() {
    assert(parse_mode(nullptr) == Mode::Desktop);
    assert(parse_mode("") == Mode::Desktop);
    assert(parse_mode("   \t\r\n") == Mode::Desktop);
    assert(parse_mode("graphos.mode=desktop") == Mode::Desktop);
    assert(parse_mode("graphos.mode=headless") == Mode::Headless);
    assert(parse_mode("net=dhcp\tgraphos.mode=headless ip=auto") == Mode::Headless);
    assert(parse_mode("other=graphos.mode=headless") == Mode::Desktop);
    assert(parse_mode("graphos.mode2=headless") == Mode::Desktop);
    assert(parse_mode("graphos.mod") == Mode::Desktop);
    assert(parse_mode("graphos.mode") == Mode::Invalid);
    assert(parse_mode("graphos.mode=") == Mode::Invalid);
    assert(parse_mode("graphos.mode=recovery") == Mode::Invalid);
    assert(parse_mode("graphos.mode=headless-extra") == Mode::Invalid);
    assert(parse_mode("graphos.mode=headless graphos.mode=desktop") == Mode::Invalid);
    assert(parse_mode("graphos.mode=headless graphos.mode=headless") == Mode::Invalid);
    std::puts("[PASS] Boot mode parser: 15 assertions");
}
