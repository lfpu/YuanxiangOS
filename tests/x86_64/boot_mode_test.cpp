#include "../../kernel/boot/boot_mode.h"
#include <cassert>
#include <cstdio>

using YuanxiangOS::Boot::Mode;
using YuanxiangOS::Boot::parse_mode;

int main() {
    assert(parse_mode(nullptr) == Mode::Desktop);
    assert(parse_mode("") == Mode::Desktop);
    assert(parse_mode("   \t\r\n") == Mode::Desktop);
    assert(parse_mode("yuanxiangos.mode=desktop") == Mode::Desktop);
    assert(parse_mode("yuanxiangos.mode=headless") == Mode::Headless);
    assert(parse_mode("net=dhcp\tyuanxiangos.mode=headless ip=auto") == Mode::Headless);
    assert(parse_mode("other=yuanxiangos.mode=headless") == Mode::Desktop);
    assert(parse_mode("yuanxiangos.mode2=headless") == Mode::Desktop);
    assert(parse_mode("yuanxiangos.mod") == Mode::Desktop);
    assert(parse_mode("yuanxiangos.mode") == Mode::Invalid);
    assert(parse_mode("yuanxiangos.mode=") == Mode::Invalid);
    assert(parse_mode("yuanxiangos.mode=recovery") == Mode::Invalid);
    assert(parse_mode("yuanxiangos.mode=headless-extra") == Mode::Invalid);
    assert(parse_mode("yuanxiangos.mode=headless yuanxiangos.mode=desktop") == Mode::Invalid);
    assert(parse_mode("yuanxiangos.mode=headless yuanxiangos.mode=headless") == Mode::Invalid);
    std::puts("[PASS] Boot mode parser: 15 assertions");
}
