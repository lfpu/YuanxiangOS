#include "../../kernel/net/lwip_port/http_boot_policy.h"
#include <cassert>
#include <cstdio>

using namespace YuanxiangOS::Net::HttpPolicy;

int main() {
    static_assert(Port == 8080, "Fixed HTTP listener port");
    assert(parse(nullptr) == Mode::Disabled);
    assert(parse("") == Mode::Disabled);
    assert(parse("yuanxiangos.mode=headless") == Mode::Disabled);
    assert(parse("yuanxiangos.http=off") == Mode::Disabled);
    assert(parse("yuanxiangos.http=on") == Mode::Enabled);
    assert(parse("yuanxiangos.mode=desktop\tyuanxiangos.http=on\r\n") == Mode::Enabled);
    assert(parse("yuanxiangos.http=on yuanxiangos.http=off") == Mode::Invalid);
    assert(parse("yuanxiangos.http=off yuanxiangos.http=on") == Mode::Invalid);
    assert(parse("yuanxiangos.http=on yuanxiangos.http=on") == Mode::Invalid);
    assert(parse("yuanxiangos.http=off yuanxiangos.http=off") == Mode::Invalid);
    assert(parse("yuanxiangos.http") == Mode::Invalid);
    assert(parse("yuanxiangos.http=") == Mode::Invalid);
    assert(parse("yuanxiangos.http=ON") == Mode::Invalid);
    assert(parse("yuanxiangos.http=1") == Mode::Invalid);
    assert(parse("yuanxiangos.http=onward") == Mode::Invalid);
    assert(parse("yuanxiangos.http=8080") == Mode::Invalid);
    assert(parse("yuanxiangos.https=on") == Mode::Disabled);
    assert(parse("yuanxiangos.http_port=80") == Mode::Disabled);
    assert(parse("other=yuanxiangos.http=on") == Mode::Disabled);
    std::puts("PASS: HTTP default-off boot policy, explicit opt-in, fixed port and duplicate/conflicting token rejection");
}
